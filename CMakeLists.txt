cmake_minimum_required(VERSION 3.16)

# 只保留基础的ESP-IDF构建系统引入
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# 声明项目名
project(esp_test)