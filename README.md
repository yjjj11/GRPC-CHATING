包含登录注册，token认证，实时一对一聊天以及群聊聊天的模块的分布式系统。
每个模块均使用grpc的远程调用，聊天记录拉取和群聊消息拉取使用kafka的主题和广播机制实现，登录注册等用户信息存储在mysql中
使用该程序必须先安装grpc模块和kafka，mysql，jsoncpp，uuid等第三方包

#编译代码
cd cpp/task
./build.sh auth server
./build.sh chat server auth
./build.sh user both auth chat

#运行代码
先用终端命令打开zookeeper和kafka
cd ./cpp/task/cmake/build
打开五个终端
分别./auth_server ./chat_server ./user_server ./user_client ./user_client
观察页面提示即可开始体验
