/**
 * @file web_server.c
 * @brief HTTP upload server for the photo frame.
 *
 * The upload page posts the selected file's raw bytes as the request body
 * (no multipart wrapper), which keeps server-side parsing trivial: read the
 * body straight into a PSRAM buffer and hand it to the photo frame.
 */
#include "web_server.h"
#include "photo_frame.h"
#include "storage.h"

#include <string.h>
#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_heap_caps.h"

static const char *TAG = "web";

/* Returns "jpg"/"png" for a recognised header, or NULL if unsupported. */
static const char *image_ext(const uint8_t *d, size_t len)
{
    static const uint8_t png_sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (len >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
        return "jpg";
    }
    if (len >= 8 && memcmp(d, png_sig, sizeof(png_sig)) == 0) {
        return "png";
    }
    return NULL;
}

/* Upload page. Kept dependency-free so it renders on any phone/PC browser. */
static const char INDEX_HTML[] =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">"
    "<title>ESP32 Photo Frame</title><style>"
    "body{font-family:system-ui,sans-serif;background:#101820;color:#eee;"
    "margin:0;display:flex;min-height:100vh;align-items:center;justify-content:center}"
    ".card{background:#1c2733;padding:28px;border-radius:14px;max-width:340px;width:90%;"
    "box-shadow:0 6px 24px #0008;text-align:center}"
    "h1{font-size:20px;margin:0 0 6px}p{color:#8ab4f8;margin:0 0 18px;font-size:14px}"
    "input[type=file]{width:100%;margin-bottom:14px;color:#eee}"
    "button{width:100%;padding:12px;border:0;border-radius:8px;background:#8ab4f8;"
    "color:#101820;font-size:16px;font-weight:600;cursor:pointer}"
    "button:disabled{opacity:.5;cursor:default}"
    "#s{margin-top:14px;font-size:14px;min-height:20px}"
    "label{display:flex;align-items:center;justify-content:space-between;gap:10px;"
    "margin-bottom:10px;font-size:14px;color:#ccc}"
    "select,.sm{flex:1;padding:8px;border-radius:8px;border:1px solid #3a4a5c;"
    "background:#101820;color:#eee;font-size:14px}"
    ".sm{width:auto;font-weight:400;cursor:pointer}"
    "#cv{width:200px;border:1px solid #3a4a5c;border-radius:6px;margin:6px auto 14px;"
    "display:none;background:#000}"
    "</style></head><body><div class=card>"
    "<h1>Photo Frame</h1><p>Pick a photo to show on the screen</p>"
    "<input id=f type=file accept=\"image/*\">"
    "<label>Layout<select id=md>"
    "<option value=fit>Fit to screen (whole photo)</option>"
    "<option value=fill>Fill screen (crop edges)</option>"
    "<option value=stretch>Stretch to screen</option>"
    "<option value=orig>Original size (center)</option>"
    "</select></label>"
    "<label>Background<select id=bg>"
    "<option value=blur>Blurred photo</option>"
    "<option value=\"#000\">Black</option>"
    "<option value=\"#fff\">White</option>"
    "</select></label>"
    "<label>Rotate<button type=button class=sm id=rb>0&deg; &#8635;</button></label>"
    "<canvas id=cv width=480 height=854></canvas>"
    "<button id=b onclick=up()>Send to display</button>"
    "<div id=s></div>"
    "<script>"
    /* Everything is composed in the browser on a canvas the exact size of the
     * panel (480x854), so the preview is exactly what the screen shows. The
     * canvas is then exported as a BASELINE JPEG (TJpgDec rejects progressive
     * ones with jd_prepare error 8). */
    "var W=480,H=854,img=null,rot=0,$=function(i){return document.getElementById(i);},"
    "f=$('f'),b=$('b'),s=$('s'),cv=$('cv'),md=$('md'),bg=$('bg'),rb=$('rb');"
    /* Draw img centred on ctx, rotated by rot, scaled kx/ky along screen axes. */
    "function put(x,kx,ky){var r=rot%180,w=img.naturalWidth*(r?ky:kx),h=img.naturalHeight*(r?kx:ky);"
    "x.save();x.translate(x.canvas.width/2,x.canvas.height/2);x.rotate(rot*Math.PI/180);"
    "x.drawImage(img,-w/2,-h/2,w,h);x.restore();}"
    "function draw(){if(!img)return;var x=cv.getContext('2d'),r=rot%180,"
    "iw=r?img.naturalHeight:img.naturalWidth,ih=r?img.naturalWidth:img.naturalHeight,"
    "fit=Math.min(W/iw,H/ih),cov=Math.max(W/iw,H/ih),m=md.value;"
    "if(bg.value=='blur'){"
    /* Cheap blur that works in every browser: draw tiny, then scale up smooth. */
    "var t=document.createElement('canvas');t.width=24;t.height=43;"
    "put(t.getContext('2d'),cov*24/W,cov*24/W);x.imageSmoothingEnabled=true;"
    "x.drawImage(t,0,0,W,H);x.fillStyle='rgba(0,0,0,.35)';x.fillRect(0,0,W,H);}"
    "else{x.fillStyle=bg.value;x.fillRect(0,0,W,H);}"
    "if(m=='fit')put(x,fit,fit);else if(m=='fill')put(x,cov,cov);"
    "else if(m=='stretch')put(x,W/iw,H/ih);else put(x,1,1);"
    "cv.style.display='block';}"
    "f.onchange=function(){var file=f.files[0];if(!file)return;var i=new Image();"
    "i.onload=function(){img=i;rot=0;rb.innerHTML='0&deg; &#8635;';draw();s.textContent='';};"
    "i.onerror=function(){s.style.color='#ff5555';s.textContent='Cannot open this image';};"
    "i.src=URL.createObjectURL(file);};"
    "md.onchange=bg.onchange=draw;"
    "rb.onclick=function(){rot=(rot+90)%360;rb.innerHTML=rot+'&deg; &#8635;';draw();};"
    "function up(){if(!img){s.textContent='Choose a file first';return;}"
    "b.disabled=true;s.style.color='#8ab4f8';s.textContent='Converting...';"
    "new Promise(function(ok,no){cv.toBlob(function(bl){bl?ok(bl):no();},'image/jpeg',0.92);})"
    ".then(function(jpg){s.textContent='Uploading '+Math.round(jpg.size/1024)+' KB...';"
    "return fetch('/upload',{method:'POST',body:jpg});}).then(function(r){"
    "return r.text().then(function(t){if(r.ok){s.style.color='#2dff22';s.textContent='Now showing on the display';}"
    "else{s.style.color='#ff5555';s.textContent=t||('Error '+r.status);}});})"
    ".catch(function(e){s.style.color='#ff5555';s.textContent='Upload failed';})"
    ".finally(function(){b.disabled=false;});}"
    "</script></div></body></html>";

static esp_err_t index_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    /* Never cache: otherwise a browser keeps running the old upload page
     * after a firmware update. */
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t upload_post(httpd_req_t *req)
{
    int total = req->content_len;
    if (total <= 0 || total > PHOTO_FRAME_MAX_IMAGE_BYTES) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        httpd_resp_sendstr(req, "Image too large (max ~1 MB) or empty");
        return ESP_FAIL;
    }

    uint8_t *buf = heap_caps_malloc(total, MALLOC_CAP_SPIRAM);
    if (buf == NULL) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "Out of memory");
        return ESP_FAIL;
    }

    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, (char *)buf + received, total - received);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            ESP_LOGW(TAG, "recv failed at %d/%d", received, total);
            heap_caps_free(buf);
            return ESP_FAIL;
        }
        received += r;
    }

    /* Validate the format, persist to flash, then load from the saved file. */
    const char *ext = image_ext(buf, total);
    if (ext == NULL) {
        heap_caps_free(buf);
        httpd_resp_set_status(req, "415 Unsupported Media Type");
        httpd_resp_sendstr(req, "Not a JPEG or PNG");
        return ESP_FAIL;
    }

    char lv_path[32];
    bool saved = storage_save_photo(buf, total, ext, lv_path, sizeof(lv_path));
    heap_caps_free(buf);
    if (!saved) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        httpd_resp_sendstr(req, "Could not save image to flash");
        return ESP_FAIL;
    }

    if (!photo_frame_show_file(lv_path)) {
        httpd_resp_set_status(req, "415 Unsupported Media Type");
        httpd_resp_sendstr(req, "Saved, but could not decode (progressive JPEG?)");
        return ESP_FAIL;
    }
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

esp_err_t web_server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    /* photo_frame_show_file() runs on this task: it probes the image
     * (lv_image_decoder_get_info -> TJpgDec's 4 KB stack buffer) and then
     * lv_snapshot_take() renders the decode on this stack too. Give it room. */
    config.stack_size = 24576;
    config.lru_purge_enable = true;
    /* Uploads can take a few seconds over Wi-Fi. */
    config.recv_wait_timeout = 15;
    config.send_wait_timeout = 15;

    httpd_handle_t server = NULL;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        return err;
    }

    httpd_uri_t index_uri = {
        .uri = "/", .method = HTTP_GET, .handler = index_get,
    };
    httpd_uri_t upload_uri = {
        .uri = "/upload", .method = HTTP_POST, .handler = upload_post,
    };
    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &upload_uri);

    ESP_LOGI(TAG, "HTTP server started");
    return ESP_OK;
}
