cmake_minimum_required(VERSION 3.16)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g -O0")

# 用 APP_NAME 存储用户传入的项目名（避免被 project() 覆盖）
set(APP_NAME "helloworld" CACHE STRING "指定要编译的项目名（如 task、logo）")
set(BUILD_TARGET "both" CACHE STRING "Specify target to build: server, client, both")
# 项目名称可以用 APP_NAME 拼接，不影响核心变量
project(${APP_NAME}_Project C CXX)

include(../cmake/common.cmake)

# -------------------------- 动态配置 proto 文件路径 --------------------------
get_filename_component(proto_file "../../protos/${APP_NAME}.proto" ABSOLUTE)  # 用 APP_NAME
get_filename_component(proto_path "${proto_file}" PATH)

# -------------------------- 动态配置生成的代码路径 --------------------------
set(proto_srcs "${CMAKE_CURRENT_BINARY_DIR}/${APP_NAME}.pb.cc")  # 用 APP_NAME
set(proto_hdrs "${CMAKE_CURRENT_BINARY_DIR}/${APP_NAME}.pb.h")
set(grpc_srcs "${CMAKE_CURRENT_BINARY_DIR}/${APP_NAME}.grpc.pb.cc")
set(grpc_hdrs "${CMAKE_CURRENT_BINARY_DIR}/${APP_NAME}.grpc.pb.h")
add_custom_command(
  OUTPUT "${proto_srcs}" "${proto_hdrs}" "${grpc_srcs}" "${grpc_hdrs}"
  COMMAND ${_PROTOBUF_PROTOC}
  ARGS --grpc_out "${CMAKE_CURRENT_BINARY_DIR}"
    --cpp_out "${CMAKE_CURRENT_BINARY_DIR}"
    -I "${proto_path}"
    --plugin=protoc-gen-grpc="${_GRPC_CPP_PLUGIN_EXECUTABLE}"
    "${proto_file}"
  DEPENDS "${proto_file}"
)

include_directories("${CMAKE_CURRENT_BINARY_DIR}")
# -------------------------- 处理多proto文件依赖 --------------------------
if(DEFINED OTHER_NAMES AND NOT "${OTHER_NAMES}" STREQUAL "")
  message(STATUS "Detected dependent modules: ${OTHER_NAMES}")

  # 将空格分隔的字符串转换为列表
  separate_arguments(OTHER_NAMES)

  foreach(dep_name IN LISTS OTHER_NAMES)
    message(STATUS "Linking dependency: ${dep_name}")

    # 假设依赖模块的 .pb/.grpc 文件在同一个 build 目录下
    set(dep_proto_srcs
      "${CMAKE_CURRENT_BINARY_DIR}/${dep_name}.pb.cc"
      "${CMAKE_CURRENT_BINARY_DIR}/${dep_name}.grpc.pb.cc"
    )
    set(dep_proto_hdrs
      "${CMAKE_CURRENT_BINARY_DIR}/${dep_name}.pb.h"
      "${CMAKE_CURRENT_BINARY_DIR}/${dep_name}.grpc.pb.h"
    )

    # 如果这些文件存在则添加，否则警告
    foreach(f ${dep_proto_srcs} ${dep_proto_hdrs})
      if(NOT EXISTS ${f})
        message(WARNING "Dependency file not found: ${f}")
      endif()
    endforeach()

    # 合并依赖的 proto 文件进当前 APP_NAME 的构建
    list(APPEND proto_srcs ${dep_proto_srcs})
    list(APPEND proto_hdrs ${dep_proto_hdrs})
    list(APPEND grpc_srcs ${dep_proto_srcs})
    list(APPEND grpc_hdrs ${dep_proto_hdrs})

  endforeach()
endif()
#-------------------------------------------------------


# -------------------------- 动态构建 gRPC 库 --------------------------
add_library(${APP_NAME}_grpc_proto  # 用 APP_NAME
  ${grpc_srcs}
  ${grpc_hdrs}
  ${proto_srcs}
  ${proto_hdrs}
)
target_link_libraries(${APP_NAME}_grpc_proto
  absl::check
  ${_REFLECTION}
  ${_GRPC_GRPCPP}
  ${_PROTOBUF_LIBPROTOBUF}
)
# -------------------------- 添加自定义头文件路径 --------------------------
# 假设 DatabaseConnectionPool 与当前 CMakeLists.txt 所在目录的源文件（如 auth_server.cc）同目录
# CMAKE_CURRENT_SOURCE_DIR 指向当前 CMakeLists.txt 所在的源文件目录
set(CONNECTION_POOL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/DatabaseConnectionPool")

set(INCLUDE_DIRECTORIES
    "${CONNECTION_POOL_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "/usr/include/librdkafka"
)
foreach(INCLUDE_DIR ${INCLUDE_DIRECTORIES})
    if(NOT EXISTS ${INCLUDE_DIR})
        message(FATAL_ERROR "头文件目录不存在: ${INCLUDE_DIR}")
    endif()
    include_directories(${INCLUDE_DIR})
endforeach()
# -------------------------- 查找 MySQL 客户端库 --------------------------
find_library(MYSQL_CLIENT_LIB mysqlclient)
if(NOT MYSQL_CLIENT_LIB)
    message(FATAL_ERROR "未找到 mysqlclient 库，请安装 MySQL 客户端开发包（如 libmysqlclient-dev）")
endif()

# -------------------------- 查找 jsoncpp 库 --------------------------
find_library(JSONCPP_LIB jsoncpp)
if(NOT JSONCPP_LIB)
    message(FATAL_ERROR "未找到 jsoncpp 库，请安装 jsoncpp 开发包（如 libjsoncpp-dev）")
endif()
# -------------------------- 查找 uuid 库（新增） --------------------------
find_library(UUID_LIB uuid)
if(NOT UUID_LIB)
    message(FATAL_ERROR "未找到 uuid 库，请安装 uuid 开发包（如：sudo apt-get install uuid-dev）")
endif()
# -------------------------- 手动查找 cppkafka 头文件和库文件（核心修改） --------------------------
find_library(CPPKAFKA_LIB cppkafka)
find_library(RDKAFKA_LIB rdkafka)
#----------------------------手动查找FTXUI库------------------------------------
find_package(ftxui REQUIRED)
#--------------------------添加自己定义的需要包含的cpp文件----------------------
#添加一起编译的实现文件
set(CONNECTION_POOL_SRCS
  "${CONNECTION_POOL_DIR}/ConnectionPool.cpp"
  "${CONNECTION_POOL_DIR}/MysqlConn.cpp"
)
foreach(src ${CONNECTION_POOL_SRCS})
  if(NOT EXISTS ${src})
    message(FATAL_ERROR "连接池实现文件不存在: ${src}")
  endif()
endforeach()
# -------------------------- 新增：根据 BUILD_TARGET 条件编译目标 --------------------------
# 1. 编译服务端（仅 server 或 both 时）
if(BUILD_TARGET STREQUAL "server" OR BUILD_TARGET STREQUAL "both")
    set(SERVER_TARGET "${APP_NAME}_server")
    add_executable(${SERVER_TARGET}
        "${SERVER_TARGET}.cc"  # 服务端代码文件（如 chat_server.cc）
        ${CONNECTION_POOL_SRCS}  # 服务端依赖连接池代码
    )
    target_link_libraries(${SERVER_TARGET}
        ${APP_NAME}_grpc_proto
        absl::check
        absl::flags
        absl::flags_parse
        absl::log
        absl::log_initialize
        ${_REFLECTION}
        ${_GRPC_GRPCPP}
        ${_PROTOBUF_LIBPROTOBUF}
        ${MYSQL_CLIENT_LIB}
        ${JSONCPP_LIB}
        ${UUID_LIB}
        ${CPPKAFKA_LIB}
        ${RDKAFKA_LIB}
    )
    message(STATUS "✅ 已启用服务端编译：${SERVER_TARGET}")
endif()

# 2. 编译客户端（仅 client 或 both 时）
if(BUILD_TARGET STREQUAL "client" OR BUILD_TARGET STREQUAL "both")
    set(CLIENT_TARGET "${APP_NAME}_client")
    add_executable(${CLIENT_TARGET}
        "${CLIENT_TARGET}.cc"  # 客户端代码文件（如 chat_client.cc）
    )
    target_link_libraries(${CLIENT_TARGET}
        ${APP_NAME}_grpc_proto
        absl::check
        absl::flags
        absl::flags_parse
        absl::log
        absl::log_initialize
        ${_REFLECTION}
        ${_GRPC_GRPCPP}
        ${_PROTOBUF_LIBPROTOBUF}
        ${CPPKAFKA_LIB}
        ${RDKAFKA_LIB}
	ftxui::screen
	ftxui::dom
  	ftxui::component
    )

    message(STATUS "✅ 已启用客户端编译：${CLIENT_TARGET}")
endif()

# 输出构建总结
message(STATUS "📌 当前构建模式：BUILD_TARGET=${BUILD_TARGET}")
