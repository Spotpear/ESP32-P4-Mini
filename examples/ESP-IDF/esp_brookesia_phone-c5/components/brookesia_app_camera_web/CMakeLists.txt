set(PROJ_SRC ${CMAKE_CURRENT_LIST_DIR})

file(GLOB_RECURSE PROJ_SRCS_C ${PROJ_SRC}/*.c)
file(GLOB_RECURSE PROJ_SRCS_CPP ${PROJ_SRC}/*.cpp)

# Gzipped web frontend (served by the HTTP server). The embedded symbol names
# (e.g. _binary_index_html_gz_start) are derived from the file base names.
set(web_files
    "web/index.html.gz"
    "web/loading.jpg.gz"
    "web/favicon.ico.gz"
    "web/assets/index.js.gz"
    "web/assets/index.css.gz")

idf_component_register(
    SRCS ${PROJ_SRCS_C} ${PROJ_SRCS_CPP}
    INCLUDE_DIRS ${PROJ_SRC}
    EMBED_TXTFILES ${web_files}
    REQUIRES example_video_common esp32_p4_platform esp_http_server
             nvs_flash esp_netif esp_event lwip esp_driver_i2c
             esp_lvgl_adapter lvgl esp_driver_ppa esp_wifi
    WHOLE_ARCHIVE
)

set_source_files_properties(
    ${PROJ_SRCS_CPP}
    PROPERTIES
        COMPILE_FLAGS "-Wno-missing-field-initializers"
)
