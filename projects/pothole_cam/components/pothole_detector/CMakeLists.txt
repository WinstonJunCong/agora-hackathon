idf_component_register(SRCS "pothole_detector.c" "roboflow_parse.c"
    INCLUDE_DIRS "include"
    REQUIRES app_pothole freertos
    PRIV_REQUIRES esp_timer)
