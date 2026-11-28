idf_component_register(SRCS "camera_preview.c"
    INCLUDE_DIRS "include"
    REQUIRES esp-gsp
    PRIV_REQUIRES app_pothole pothole_detector esp_driver_ppa esp_driver_jpeg esp_mm esp_timer freertos log)
