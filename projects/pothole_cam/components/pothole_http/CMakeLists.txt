idf_component_register(SRCS "pothole_http.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES camera_preview pothole_detector app_pothole esp_http_server esp_timer log)
