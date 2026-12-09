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

/* Upload page. Kept dependency-free so it renders on any phone/PC browser.
 * Drag & drop or pick a photo, choose layout/background/rotation, then zoom
 * (slider, mouse wheel, pinch) and drag the preview to choose the part that
 * is shown. Everything is composed in the browser on a canvas the exact size
 * of the panel (480x854), so the preview is exactly what the screen shows; it
 * is exported as a BASELINE JPEG (TJpgDec rejects progressive ones with
 * jd_prepare error 8). */
static const char INDEX_HTML[] =
    "<!doctype html><html><head><meta charset=utf-8>\n"
    "<meta name=viewport content=\"width=device-width,initial-scale=1\">\n"
    "<title>ESP32 Photo Frame</title><style>\n"
    "body{font-family:system-ui,sans-serif;background:#101820;color:#eee;margin:0;display:flex;min-height:100vh;align-items:center;justify-content:center}\n"
    ".card{background:#1c2733;padding:24px;border-radius:14px;max-width:360px;width:92%;box-shadow:0 6px 24px #0008;text-align:center}\n"
    "h1{font-size:20px;margin:0 0 6px}p{color:#8ab4f8;margin:0 0 14px;font-size:14px}\n"
    "#dz{border:2px dashed #3a4a5c;border-radius:10px;padding:18px 10px;margin-bottom:14px;color:#aab;font-size:14px;cursor:pointer}\n"
    "#dz.on{border-color:#8ab4f8;background:#8ab4f81a;color:#fff}\n"
    "#f{display:none}\n"
    "button{width:100%;padding:12px;border:0;border-radius:8px;background:#8ab4f8;color:#101820;font-size:16px;font-weight:600;cursor:pointer}\n"
    "button:disabled{opacity:.5;cursor:default}\n"
    "#s{margin-top:14px;font-size:14px;min-height:20px}\n"
    "label{display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:10px;font-size:14px;color:#ccc}\n"
    "select,.sm{flex:1;padding:8px;border-radius:8px;border:1px solid #3a4a5c;background:#101820;color:#eee;font-size:14px}\n"
    ".sm{width:auto;font-weight:400;cursor:pointer}\n"
    "input[type=range]{flex:1}\n"
    "#zv{min-width:44px;text-align:right}\n"
    "#ed{display:none}\n"
    "#cv{width:240px;border:1px solid #3a4a5c;border-radius:6px;margin:4px auto 6px;display:block;background:#000;touch-action:none;cursor:grab}\n"
    "#cv:active{cursor:grabbing}\n"
    ".hint{font-size:12px;color:#889;margin-bottom:12px}\n"
    "</style></head><body><div class=card>\n"
    "<h1>Photo Frame</h1><p>Drop a photo, then zoom and drag to pick what shows</p>\n"
    "<div id=dz>Drop a photo here<br>or tap to choose</div>\n"
    "<input id=f type=file accept=\"image/*\">\n"
    "<div id=ed>\n"
    "<label>Layout<select id=md>\n"
    "<option value=fill>Fill screen (crop edges)</option>\n"
    "<option value=fit>Fit to screen (whole photo)</option>\n"
    "<option value=stretch>Stretch to screen</option>\n"
    "<option value=orig>Original size</option>\n"
    "</select></label>\n"
    "<label>Background<select id=bg>\n"
    "<option value=blur>Blurred photo</option>\n"
    "<option value=\"#000\">Black</option>\n"
    "<option value=\"#fff\">White</option>\n"
    "</select></label>\n"
    "<label>Zoom<input id=zm type=range min=20 max=500 value=100><span id=zv>100%</span></label>\n"
    "<label>Rotate<button type=button class=sm id=rb>0&deg; &#8635;</button><button type=button class=sm id=rs>Reset view</button></label>\n"
    "<canvas id=cv width=480 height=854></canvas>\n"
    "<div class=hint>Drag the preview to move &middot; scroll or pinch to zoom</div>\n"
    "</div>\n"
    "<button id=b>Send to display</button>\n"
    "<div id=s></div>\n"
    "<script>\n"
    "var W=480,H=854,img=null,rot=0,z=1,ox=0,oy=0,\n"
    "$=function(i){return document.getElementById(i);},\n"
    "f=$('f'),b=$('b'),s=$('s'),cv=$('cv'),md=$('md'),bg=$('bg'),rb=$('rb'),rs=$('rs'),\n"
    "zm=$('zm'),zv=$('zv'),dz=$('dz'),ed=$('ed');\n"
    "function msg(t,c){s.style.color=c||'#8ab4f8';s.textContent=t;}\n"
    "function put(x,kx,ky,dx,dy){var r=rot%180,w=img.naturalWidth*(r?ky:kx),h=img.naturalHeight*(r?kx:ky);\n"
    "x.save();x.translate(x.canvas.width/2+dx,x.canvas.height/2+dy);x.rotate(rot*Math.PI/180);\n"
    "x.drawImage(img,-w/2,-h/2,w,h);x.restore();}\n"
    "function dims(){var r=rot%180;return r?[img.naturalHeight,img.naturalWidth]:[img.naturalWidth,img.naturalHeight];}\n"
    "function base(){var d=dims(),m=md.value,k;\n"
    "if(m=='fit'){k=Math.min(W/d[0],H/d[1]);return[k,k];}\n"
    "if(m=='fill'){k=Math.max(W/d[0],H/d[1]);return[k,k];}\n"
    "if(m=='stretch')return[W/d[0],H/d[1]];return[1,1];}\n"
    "function draw(){if(!img)return;var x=cv.getContext('2d'),d=dims(),cov=Math.max(W/d[0],H/d[1]),k=base();\n"
    "if(bg.value=='blur'){var t=document.createElement('canvas');t.width=24;t.height=43;\n"
    "put(t.getContext('2d'),cov*24/W,cov*24/W,0,0);x.imageSmoothingEnabled=true;\n"
    "x.drawImage(t,0,0,W,H);x.fillStyle='rgba(0,0,0,.35)';x.fillRect(0,0,W,H);}\n"
    "else{x.fillStyle=bg.value;x.fillRect(0,0,W,H);}\n"
    "put(x,k[0]*z,k[1]*z,ox,oy);zm.value=Math.round(z*100);zv.textContent=Math.round(z*100)+'%';}\n"
    "function setZ(nz,cx,cy){nz=Math.max(0.2,Math.min(5,nz));if(cx===undefined){cx=W/2;cy=H/2;}\n"
    "var px=(cx-W/2-ox)/z,py=(cy-H/2-oy)/z;ox=cx-W/2-px*nz;oy=cy-H/2-py*nz;z=nz;draw();}\n"
    "function reset(){z=1;ox=0;oy=0;draw();}\n"
    "function load(file){if(!file)return;\n"
    "if(file.type&&!/^image\\//.test(file.type)){msg('That is not an image','#ff5555');return;}\n"
    "var i=new Image();i.onload=function(){img=i;rot=0;rb.innerHTML='0&deg; &#8635;';ed.style.display='block';reset();msg('');};\n"
    "i.onerror=function(){msg('Cannot open this image','#ff5555');};i.src=URL.createObjectURL(file);}\n"
    "f.onchange=function(){load(f.files[0]);f.value='';};\n"
    "dz.onclick=function(){f.click();};\n"
    "['dragenter','dragover'].forEach(function(n){document.addEventListener(n,function(e){e.preventDefault();dz.classList.add('on');});});\n"
    "document.addEventListener('dragleave',function(e){if(!e.relatedTarget)dz.classList.remove('on');});\n"
    "document.addEventListener('drop',function(e){e.preventDefault();dz.classList.remove('on');\n"
    "var l=e.dataTransfer&&e.dataTransfer.files;if(l&&l.length)load(l[0]);});\n"
    "md.onchange=reset;bg.onchange=draw;rs.onclick=reset;\n"
    "zm.oninput=function(){setZ(zm.value/100);};\n"
    "rb.onclick=function(){rot=(rot+90)%360;rb.innerHTML=rot+'&deg; &#8635;';reset();};\n"
    "var pts={},pd=0;\n"
    "function sc(){return cv.width/cv.getBoundingClientRect().width;}\n"
    "cv.onpointerdown=function(e){cv.setPointerCapture(e.pointerId);pts[e.pointerId]=[e.clientX,e.clientY];pd=0;};\n"
    "cv.onpointermove=function(e){var p=pts[e.pointerId];if(!p||!img)return;var ids=Object.keys(pts),k=sc();\n"
    "if(ids.length==1){ox+=(e.clientX-p[0])*k;oy+=(e.clientY-p[1])*k;pts[e.pointerId]=[e.clientX,e.clientY];draw();}\n"
    "else if(ids.length==2){pts[e.pointerId]=[e.clientX,e.clientY];var a=pts[ids[0]],c=pts[ids[1]],\n"
    "d=Math.hypot(a[0]-c[0],a[1]-c[1]),r=cv.getBoundingClientRect();\n"
    "if(pd)setZ(z*d/pd,((a[0]+c[0])/2-r.left)*k,((a[1]+c[1])/2-r.top)*k);pd=d;}};\n"
    "cv.onpointerup=cv.onpointercancel=function(e){delete pts[e.pointerId];pd=0;};\n"
    "cv.addEventListener('wheel',function(e){if(!img)return;e.preventDefault();var r=cv.getBoundingClientRect(),k=sc();\n"
    "setZ(z*(e.deltaY<0?1.1:1/1.1),(e.clientX-r.left)*k,(e.clientY-r.top)*k);},{passive:false});\n"
    "b.onclick=function(){if(!img){msg('Choose a photo first');return;}\n"
    "b.disabled=true;msg('Converting...');\n"
    "new Promise(function(ok,no){cv.toBlob(function(bl){bl?ok(bl):no();},'image/jpeg',0.92);})\n"
    ".then(function(jpg){msg('Uploading '+Math.round(jpg.size/1024)+' KB...');\n"
    "return fetch('/upload',{method:'POST',body:jpg});}).then(function(r){\n"
    "return r.text().then(function(t){if(r.ok)msg('Now showing on the display','#2dff22');\n"
    "else msg(t||('Error '+r.status),'#ff5555');});})\n"
    ".catch(function(){msg('Upload failed','#ff5555');})\n"
    ".finally(function(){b.disabled=false;});};\n"
    "</script></div></body></html>\n";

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
