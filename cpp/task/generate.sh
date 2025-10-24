protoc -I ../../protos --cpp_out=./cmake/build ../../protos/$1.proto
protoc -I ../../protos --grpc_out=./cmake/build --plugin=protoc-gen-grpc=`which grpc_cpp_plugin` ../../protos/$1.proto
