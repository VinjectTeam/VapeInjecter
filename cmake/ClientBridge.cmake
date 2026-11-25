set(PRODUCT_JAR "" CACHE FILEPATH "External Java payload embedded in the native bridge")
set(JDK_HOME "$ENV{JAVA_HOME}" CACHE PATH "JDK providing JNI/JVMTI headers")
if(NOT EXISTS "${PRODUCT_JAR}" OR NOT EXISTS "${JDK_HOME}/include/jvmti.h")
 message(FATAL_ERROR "Set PRODUCT_JAR and JDK_HOME to the payload and an installed JDK")
endif()
file(SHA256 "${PRODUCT_JAR}" PRODUCT_SHA256)
file(TO_CMAKE_PATH "${PRODUCT_JAR}" PRODUCT_JAR_RESOURCE)
configure_file(native/payload.rc.in generated/payload.rc @ONLY)
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/payload.rc"
 APPEND PROPERTY OBJECT_DEPENDS "${PRODUCT_JAR}")
add_library(VapeLauncherAgent SHARED native/bridge/runtime_entry.c
 native/bridge/native_methods.c native/bridge/bootstrap_service.c native/load_status.c
 "${CMAKE_CURRENT_BINARY_DIR}/generated/payload.rc")
target_include_directories(VapeLauncherAgent PRIVATE native/bridge "${JDK_HOME}/include" "${JDK_HOME}/include/win32")
target_compile_definitions(VapeLauncherAgent PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(VapeLauncherAgent PRIVATE /W3 /utf-8)
target_link_libraries(VapeLauncherAgent PRIVATE user32 ws2_32)
set_target_properties(VapeLauncherAgent PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
