#include "file_sys.h"
#include <stdio.h>
#include <string.h>
#include <fcntl.h>

int main() {
    printf("=== 文件系统测试 ===\n");
    
    //  创建磁盘镜像
    if (disk_open("disk.img") < 0) {
        printf("创建磁盘镜像失败\n");
        return -1;
    }
    printf("✓ 磁盘镜像创建成功\n");
    
    //  格式化文件系统
    if (fs_format() < 0) {
        printf("格式化失败\n");
        return -1;
    }
    printf("✓ 文件系统格式化成功\n");
    
    //  挂载文件系统
    if (fs_mount() < 0) {
        printf("挂载失败\n");
        return -1;
    }
    printf("✓ 文件系统挂载成功\n");
    
    //  测试创建文件
    printf("\n--- 测试创建文件 ---\n");
    if (fs_create("/test.txt") == 0) {
        printf("✓ 文件创建成功: /test.txt\n");
    } else {
        printf("✗ 文件创建失败\n");
    }
    
    //  测试打开文件
    printf("\n--- 测试打开文件 ---\n");
    int fd = fs_open("/test.txt", O_RDWR);
    if (fd >= 0) {
        printf("✓ 文件打开成功，文件描述符: %d\n", fd);
    } else {
        printf("✗ 文件打开失败\n");
    }
    
    //  测试写入文件
    printf("\n--- 测试写入文件 ---\n");
    char write_data[] = "Hello, File System!";
    int write_result = fs_write(fd, write_data, strlen(write_data));
    if (write_result > 0) {
        printf("✓ 写入成功，写入 %d 字节\n", write_result);
    } else {
        printf("✗ 写入失败\n");
    }
    
    //  测试读取文件
    printf("\n--- 测试读取文件 ---\n");
    char read_data[100] = {0};
    fs_lseek(fd, 0, SEEK_SET); // 回到文件开头
    int read_result = fs_read(fd, read_data, sizeof(read_data) - 1);
    if (read_result > 0) {
        printf("✓ 读取成功，读取 %d 字节: %s\n", read_result, read_data);
    } else {
        printf("✗ 读取失败\n");
    }
    
    //  测试关闭文件
    printf("\n--- 测试关闭文件 ---\n");
    if (fs_close(fd) == 0) {
        printf("✓ 文件关闭成功\n");
    } else {
        printf("✗ 文件关闭失败\n");
    }
    
    //  测试删除文件
    printf("\n--- 测试删除文件 ---\n");
    if (fs_unlink("/test.txt") == 0) {
        printf("✓ 文件删除成功\n");
    } else {
        printf("✗ 文件删除失败\n");
    }
    
    //  卸载文件系统
    printf("\n--- 卸载文件系统 ---\n");
    if (fs_umount() == 0) {
        printf("✓ 文件系统卸载成功\n");
    } else {
        printf("✗ 文件系统卸载失败\n");
    }
    
    disk_close();
    printf("\n=== 测试完成 ===\n");
    return 0;
}