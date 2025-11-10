#ifndef __FILE_SYS_H__
#define __FILE_SYS_H__
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>

// 手动定义文件类型常量
#define S_IFMT   0170000   // 文件类型掩码
#define S_IFDIR  0040000   // 目录
#define S_IFREG  0100000   // 普通文件
#define S_IRWXU  00700     // 用户读写执行权限
#define S_IRUSR  00400     // 用户读权限
#define S_IWUSR  00200     // 用户写权限
#define S_IXUSR  00100     // 用户执行权限
#define S_IRWXG  00070     // 组权限
#define S_IRWXO  00007     // 其他用户权限

#define S_ISDIR(mode)  (((mode) & S_IFMT) == S_IFDIR)
#define S_ISREG(mode)  (((mode) & S_IFMT) == S_IFREG)

#define DISK_SIZE (10 * 1024 * 1024) // 10MB
#define BLOCK_SIZE 512 // 每一块的大小
#define TOTAL_BLOCKS (DISK_SIZE / BLOCK_SIZE)
#define INODE_BLOCKS 1024
#define DATA_BLOCKS (TOTAL_BLOCKS - INODE_BLOCKS - 2) // 减去超级块和位图块
#define SUPERBLOCK_POS 0
#define BITMAP_POS 1
#define INODE_TABLE_POS 2
#define DATA_REGION_POS (INODE_TABLE_POS + INODE_BLOCKS)
#define MAX_FILENAME_LEN 256
#define MAX_OPEN_FILES 32 // 最大打开文件数
#define INVALID_FD -1 // 非法的文件描述符
// 超级块结构
struct superblock {
    uint32_t magic; // 魔数
    uint32_t total_blocks; // 总块数
    uint32_t inode_blocks; // inode 块数
    uint32_t data_blocks; // 数据块数
    uint32_t free_blocks; // 空闲块数
    uint32_t free_inodes; // 空闲 inode 数
    uint32_t root_inode; // 根目录 inode
};
// Inode 结构
struct inode {
    uint32_t mode; // 文件类型和权限
    uint32_t size; // 文件大小
    uint32_t blocks; // 使用的块数
    uint32_t direct[12]; // 直接指针
    uint32_t indirect; // 一级间接指针
    uint32_t double_indirect; // 二级间接指针
    uint32_t ctime; // 创建时间
    uint32_t mtime; // 修改时间
};
// 目录项结构
struct dirent {
    uint32_t inode; // inode 编号
    char name[MAX_FILENAME_LEN]; // 文件名
};
// 文件描述符结构
struct file_descriptor {
    int used; // 是否使用
    uint32_t inode; // inode 编号
    uint32_t pos; // 文件位置
    int mode; // 打开模式
};
// 全局变量
extern int disk_fd;
extern struct superblock sb;
extern struct file_descriptor fd_table[MAX_OPEN_FILES];
extern uint8_t *block_bitmap;
// 系统调用声明
int disk_open(const char *filename);
void disk_close();
int read_block(uint32_t block_num, void *buf);
int write_block(uint32_t block_num, const void *buf);
int fs_format();
int fs_mount();
int fs_umount();
int fs_create(const char *path);
int fs_open(const char *path, int mode);
int fs_close(int fd);
int fs_read(int fd, void *buf, size_t count);
int fs_write(int fd, const void *buf, size_t count);
int fs_unlink(const char *path);
uint32_t allocate_block();
void free_block(uint32_t block_num);
uint32_t allocate_inode();
void free_inode(uint32_t inode_num);
//新添加的函数
uint32_t get_physical_block(struct inode *node, uint32_t logical_block);
int set_physical_block(struct inode *node, uint32_t logical_block, uint32_t phys_block);
int remove_dirent_from_parent(uint32_t parent_ino, const char *filename);
int write_inode(uint32_t inode_num, struct inode *node);
int read_inode(uint32_t inode_num, struct inode *node);
int add_dirent_to_parent(uint32_t parent_ino, struct dirent *new_ent);
uint32_t find_dirent(uint32_t dir_ino, const char *filename);
int fs_lseek(int fd, off_t offset, int whence);  


#endif
