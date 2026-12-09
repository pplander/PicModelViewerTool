#pragma once

// GDAL 的进程级初始化与清理。
// 头文件不暴露 GDAL 类型，调用方无需把 GDAL 的头文件目录加进 include 路径。

void ensureGdalRegistered();

// GDAL 在 DLL 卸载阶段（DllMain -> GDALDestroy）会再跑一遍清理，
// 部分版本上会在 VSIFileManager 析构时访问空指针（进程以 0xC0000005 退出）。
// 退出前主动按 GDAL 的顺序清理，之后 DllMain 里的清理就只剩空操作。
// 必须在所有 GDALDataset 都已关闭之后调用。
void shutdownGdal();
