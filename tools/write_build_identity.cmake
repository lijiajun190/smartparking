if(NOT DEFINED IMAGE OR NOT EXISTS "${IMAGE}" OR NOT DEFINED VERSION)
    message(FATAL_ERROR "Image and compiled version are required")
endif()
file(SHA256 "${IMAGE}" image_sha256)
get_filename_component(image_dir "${IMAGE}" DIRECTORY)
file(WRITE "${image_dir}/firmware_build.json"
    "{\n  \"schema\": 1,\n  \"version\": \"${VERSION}\",\n  \"image_sha256\": \"${image_sha256}\"\n}\n")
