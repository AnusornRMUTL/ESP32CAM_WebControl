#include "Arduino.h"
#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "fb_gfx.h"
#include "img_converters.h"
#include "soc/rtc_cntl_reg.h" // disable brownout problems
#include "soc/soc.h"          // disable brownout problems
#include <WiFi.h>

#include "camera_pins.h"
#include "index_html.h"

// Set Wi-Fi Access Point Credentials
const char *ap_ssid = "ESP32-CAM";
const char *ap_password = "";

httpd_handle_t camera_httpd = NULL;
httpd_handle_t stream_httpd = NULL;

static esp_err_t index_handler(httpd_req_t *req) {
  Serial.println("[WEB] Request for index page (/)");
  httpd_resp_set_type(req, "text/html");
  esp_err_t res =
      httpd_resp_send(req, (const char *)INDEX_HTML, strlen(INDEX_HTML));
  if (res == ESP_OK) {
    Serial.println("[WEB] Index page sent successfully");
  } else {
    Serial.println("[WEB] Failed to send index page");
  }
  return res;
}

static esp_err_t stream_handler(httpd_req_t *req) {
  Serial.println("[STREAM] Client requested video stream");
  camera_fb_t *fb = NULL;
  esp_err_t res = ESP_OK;
  size_t _jpg_buf_len = 0;
  uint8_t *_jpg_buf = NULL;
  char *part_buf[64];

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  res = httpd_resp_set_type(
      req, "multipart/x-mixed-replace;boundary=123456789000000000000987654321");
  if (res != ESP_OK) {
    Serial.println("[STREAM] Failed to set response type");
    return res;
  }

  Serial.println("[STREAM] Starting stream loop...");
  uint32_t frame_count = 0;

  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("[STREAM] Camera capture failed (frame buffer is null)");
      res = ESP_FAIL;
    } else {
      if (fb->format != PIXFORMAT_JPEG) {
        bool jpeg_converted = frame2jpg(fb, 80, &_jpg_buf, &_jpg_buf_len);
        esp_camera_fb_return(fb);
        fb = NULL;
        if (!jpeg_converted) {
          Serial.println("[STREAM] JPEG compression failed");
          res = ESP_FAIL;
        }
      } else {
        _jpg_buf_len = fb->len;
        _jpg_buf = fb->buf;
      }
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(
          req, "\r\n--123456789000000000000987654321\r\n", 36);
    }
    if (res == ESP_OK) {
      size_t hlen = snprintf((char *)part_buf, 64,
                             "Content-Type: image/jpeg\r\n"
                             "Content-Length: %u\r\n\r\n",
                             _jpg_buf_len);
      res = httpd_resp_send_chunk(req, (const char *)part_buf, hlen);
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, (const char *)_jpg_buf, _jpg_buf_len);
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, "\r\n", 2);
    }
    if (fb) {
      esp_camera_fb_return(fb);
      fb = NULL;
      _jpg_buf = NULL;
    } else if (_jpg_buf) {
      free(_jpg_buf);
      _jpg_buf = NULL;
    }
    if (res != ESP_OK) {
      Serial.println("[STREAM] Client disconnected or stream error");
      break;
    }
    frame_count++;
    if (frame_count % 30 == 0) {
      Serial.printf("[STREAM] Sent %u frames\n", frame_count);
    }
  }
  return res;
}

static esp_err_t cmd_handler(httpd_req_t *req) {
  Serial.println("[CMD] Control command received");
  char *buf;
  size_t buf_len;
  char variable[32] = {
      0,
  };
  char value[32] = {
      0,
  };

  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = (char *)malloc(buf_len);
    if (!buf) {
      Serial.println("[CMD] Memory allocation failed");
      httpd_resp_send_500(req);
      return ESP_FAIL;
    }
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      Serial.printf("[CMD] Raw query: %s\n", buf);
      // Manual simple parsing instead of httpd_query_key_value due to bugs
      char *var_ptr = strstr(buf, "var=");
      char *val_ptr = strstr(buf, "val=");
      if (var_ptr && val_ptr) {
        var_ptr += 4; // skip "var="
        val_ptr += 4; // skip "val="
        // copy up to '&' or end of string
        char *end_var = strchr(var_ptr, '&');
        int len_var = end_var ? (end_var - var_ptr) : strlen(var_ptr);
        if (len_var > sizeof(variable) - 1)
          len_var = sizeof(variable) - 1;
        strncpy(variable, var_ptr, len_var);
        variable[len_var] = '\0';

        char *end_val = strchr(val_ptr, '&');
        int len_val = end_val ? (end_val - val_ptr) : strlen(val_ptr);
        if (len_val > sizeof(value) - 1)
          len_val = sizeof(value) - 1;
        strncpy(value, val_ptr, len_val);
        value[len_val] = '\0';
        Serial.printf("[CMD] Parsed variable: '%s', value: '%s'\n", variable,
                      value);
      } else {
        Serial.println("[CMD] Failed to find var or val in query");
        free(buf);
        httpd_resp_send_404(req);
        return ESP_FAIL;
      }
    } else {
      Serial.println("[CMD] Failed to get query string using buffer");
      free(buf);
      httpd_resp_send_404(req);
      return ESP_FAIL;
    }
    free(buf);
  } else {
    Serial.println("[CMD] Empty query string length");
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }

  int val = atoi(value);
  sensor_t *s = esp_camera_sensor_get();
  int res = 0;

  Serial.printf("[CMD] Applying setting: %s = %d\n", variable, val);
  if (!strcmp(variable, "framesize")) {
    if (s->pixformat == PIXFORMAT_JPEG) {
      res = s->set_framesize(s, (framesize_t)val);
      if (res == 0)
        Serial.println("[CMD] Framesize updated");
    }
  } else if (!strcmp(variable, "quality")) {
    res = s->set_quality(s, val);
    if (res == 0)
      Serial.println("[CMD] Quality updated");
  } else if (!strcmp(variable, "contrast")) {
    res = s->set_contrast(s, val);
    if (res == 0)
      Serial.println("[CMD] Contrast updated");
  } else if (!strcmp(variable, "brightness")) {
    res = s->set_brightness(s, val);
    if (res == 0)
      Serial.println("[CMD] Brightness updated");
  } else if (!strcmp(variable, "saturation")) {
    res = s->set_saturation(s, val);
    if (res == 0)
      Serial.println("[CMD] Saturation updated");
  } else if (!strcmp(variable, "special_effect")) {
    res = s->set_special_effect(s, val);
    if (res == 0)
      Serial.println("[CMD] Special effect updated");
  } else if (!strcmp(variable, "hmirror")) {
    res = s->set_hmirror(s, val);
    if (res == 0)
      Serial.println("[CMD] H-mirror updated");
  } else if (!strcmp(variable, "vflip")) {
    res = s->set_vflip(s, val);
    if (res == 0)
      Serial.println("[CMD] V-flip updated");
  } else if (!strcmp(variable, "awb")) {
    res = s->set_whitebal(s, val);
    if (res == 0)
      Serial.println("[CMD] AWB updated");
  } else {
    Serial.printf("[CMD] Unknown variable: %s\n", variable);
    res = -1;
  }

  if (res) {
    Serial.println("[CMD] Failed to apply setting!");
    return httpd_resp_send_500(req);
  }

  Serial.println("[CMD] Setting applied successfully");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, NULL, 0);
}

void startCameraServer() {
  Serial.println("[SERVER] Starting HTTP server...");
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 80;

  httpd_uri_t index_uri = {.uri = "/",
                           .method = HTTP_GET,
                           .handler = index_handler,
                           .user_ctx = NULL};

  httpd_uri_t cmd_uri = {.uri = "/control",
                         .method = HTTP_GET,
                         .handler = cmd_handler,
                         .user_ctx = NULL};

  httpd_uri_t stream_uri = {.uri = "/stream",
                            .method = HTTP_GET,
                            .handler = stream_handler,
                            .user_ctx = NULL};

  if (httpd_start(&camera_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(camera_httpd, &index_uri);
    httpd_register_uri_handler(camera_httpd, &cmd_uri);
    Serial.println(
        "[SERVER] Control HTTP server started successfully on port 80");
  } else {
    Serial.println("[SERVER] Failed to start Control HTTP server!");
  }

  // Start a completely separate server for the video stream so the while(true)
  // block doesn't block the UI control requests.
  config.server_port = 81;
  config.ctrl_port = 32769; // Needs a different control port to avoid conflict
  if (httpd_start(&stream_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(stream_httpd, &stream_uri);
    Serial.println(
        "[SERVER] Stream HTTP server started successfully on port 81");
  } else {
    Serial.println("[SERVER] Failed to start Stream HTTP server!");
  }
}

void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); // disable brownout detector

  Serial.begin(115200);
  Serial.setDebugOutput(true);
  Serial.println();
  Serial.println("=========================================");
  Serial.println("     ESP32-CAM Web Control AP Mode       ");
  Serial.println("=========================================");

  Serial.println("[SETUP] Configuring camera...");
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  // init with high specs to pre-allocate larger buffers
  if (psramFound()) {
    Serial.println("[SETUP] PSRAM found, using high resolution config");
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 10;
    config.fb_count = 2;
  } else {
    Serial.println("[SETUP] PSRAM NOT found, using lower resolution config");
    config.frame_size = FRAMESIZE_SVGA;
    config.jpeg_quality = 12;
    config.fb_count = 1;
  }

  // Camera init
  Serial.println("[SETUP] Initializing camera...");
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[SETUP] Camera init failed with error 0x%x\n", err);
    return;
  }
  Serial.println("[SETUP] Camera initialized successfully");

  sensor_t *s = esp_camera_sensor_get();
  // initial sensors are flipped vertically and colors are a bit saturated
  if (s->id.PID == OV3660_PID) {
    Serial.println("[SETUP] Optimizing OV3660 sensor settings");
    s->set_brightness(s, 1);  // up the brightness just a bit
    s->set_saturation(s, -2); // lower the saturation
  }

  // Set default orientation for most ESP32-CAM boards
  s->set_vflip(s, 1);
  s->set_hmirror(s, 1);

  Serial.println("[SETUP] Configuring Wi-Fi Access Point (AP)...");

  // Set ESP32 to AP mode ONLY (stops it from trying to be a station)
  WiFi.mode(WIFI_AP);

  // Start the Access Point
  bool ap_status = WiFi.softAP(ap_ssid, ap_password);

  if (ap_status) {
    IPAddress IP = WiFi.softAPIP();
    Serial.println("[SETUP] AP mode started successfully!");
    Serial.print("[SETUP] AP SSID: ");
    Serial.println(ap_ssid);
    Serial.print("[SETUP] AP Password: ");
    Serial.println(ap_password);
    Serial.print("[SETUP] AP IP address: ");
    Serial.println(IP);
    Serial.println("[SETUP] -----------------------------------------");
    Serial.println(
        "[SETUP] -> Please connect your device to this Wi-Fi network.");
    Serial.print("[SETUP] -> Then open browser and go to: http://");
    Serial.println(IP);
    Serial.println("[SETUP] -----------------------------------------");
  } else {
    Serial.println("[SETUP] Failed to start AP!");
  }

  startCameraServer();
  Serial.println("[SETUP] System is fully initialized and ready!");
}

void loop() {
  // Do nothing
}
