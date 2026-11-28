if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/secrets.h")
    message(FATAL_ERROR "Missing components/pothole_infer/secrets.h: copy secrets.example.h and set POTHOLE_ROBOFLOW_API_KEY")
endif()
idf_component_register(SRCS "pothole_infer.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "."
    PRIV_REQUIRES camera_preview pothole_detector esp_http_client mbedtls
        esp_timer freertos log)
