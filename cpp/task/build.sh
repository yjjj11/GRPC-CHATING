#!/bin/bash
# 修复后用法: ./build.sh <APP_NAME> <BUILD_TARGET> [OTHER_NAMES...]
# 示例1: 编译 chat 项目，仅构建服务端，无依赖模块
#   ./build.sh chat server
# 示例2: 编译 chat 项目，构建两者，依赖 auth 模块
#   ./build.sh chat both auth
# 示例3: 编译 user 项目，仅构建客户端，依赖 auth、logger 模块
#   ./build.sh user client auth logger

# -------------------------- 1. 参数校验 --------------------------
# 检查至少传递 2 个必要参数（APP_NAME + BUILD_TARGET）
if [ $# -lt 2 ]; then
    echo "❌ 参数不足！正确用法:"
    echo "   ./build.sh <APP_NAME> <BUILD_TARGET> [OTHER_NAMES...]"
    echo "   BUILD_TARGET 可选值: server, client, both"
    echo "   示例: ./build.sh chat server auth"
    exit 1
fi

# -------------------------- 2. 正确处理参数 --------------------------
APP_NAME=$1                  # 第 1 个参数：项目名（如 chat、user）
BUILD_TARGET=$2              # 第 2 个参数：构建目标（server/client/both）
shift 2                      # 移除前 2 个必要参数，剩余为依赖模块
OTHER_NAMES="$@"             # 后续参数：依赖模块（如 auth、payment）

# -------------------------- 3. 校验 BUILD_TARGET 合法性 --------------------------
if [[ ! "$BUILD_TARGET" =~ ^(server|client|both)$ ]]; then
    echo "❌ 无效的 BUILD_TARGET: $BUILD_TARGET"
    echo "   可选值：server（仅服务端）、client（仅客户端）、both（两者）"
    exit 1
fi

# -------------------------- 4. 构建目录处理 --------------------------
BUILD_DIR="./cmake/build"
mkdir -p $BUILD_DIR
cd $BUILD_DIR || exit 1  # 若目录切换失败，直接退出

# -------------------------- 5. 执行 CMake + Make --------------------------
if [ -n "$OTHER_NAMES" ]; then
    echo "📌 开始构建: 项目=$APP_NAME, 目标=$BUILD_TARGET, 依赖=$OTHER_NAMES"
    cmake -DAPP_NAME=$APP_NAME -DBUILD_TARGET="$BUILD_TARGET" -DOTHER_NAMES="${OTHER_NAMES}" ../..
else
    echo "📌 开始构建: 项目=$APP_NAME, 目标=$BUILD_TARGET, 无依赖模块"
    cmake -DAPP_NAME=$APP_NAME -DBUILD_TARGET="$BUILD_TARGET" ../..
fi

# 检查 CMake 执行结果，失败则退出
if [ $? -ne 0 ]; then
    echo "❌ CMake 配置失败！"
    exit 1
fi

# 并行编译（使用所有可用核心）
echo "🔨 开始编译..."
make -j $(nproc)  # $(nproc) 自动获取 CPU 核心数，优化编译速度

# 编译结果检查
if [ $? -eq 0 ]; then
    echo "✅ 构建成功！可执行文件在 $BUILD_DIR 目录下"
else
    echo "❌ 编译失败！"
    exit 1
fi
