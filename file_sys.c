#include "file_sys.h"
#include <stdio.h>
#include <sys/types.h>
#include <time.h> 
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

// ========== 全局变量定义（在这里分配内存） ==========

int disk_fd = -1;
struct superblock sb;
struct file_descriptor fd_table[MAX_OPEN_FILES];
uint8_t *block_bitmap = NULL;


/*---------辅助函数--------------*/

//路径解析函数
int parse_path(const char *full_path, char *parent_path, char *filename) {
    if (!full_path || !parent_path || !filename) return -1;
    
    // 查找最后一个'/'
    const char *last_slash = strrchr(full_path, '/');
    if (!last_slash) return -1;
    
    // 提取父目录路径
    size_t parent_len = last_slash - full_path;
    if (parent_len == 0) {
        // 根目录情况："/file"
        strcpy(parent_path, "/");
    } else {
        strncpy(parent_path, full_path, parent_len);
        parent_path[parent_len] = '\0';
    }
    
    // 提取文件名
    strncpy(filename, last_slash + 1, MAX_FILENAME_LEN - 1);
    filename[MAX_FILENAME_LEN - 1] = '\0';
    
    if (strlen(filename) == 0) return -1; // 无效文件名
    
    return 0;
}

//路径查找函数
uint32_t find_inode_by_path(const char *path) {
    // 简化实现：假设只在根目录查找
    if (!path || path[0] != '/') return INVALID_FD;
    
    const char *filename = path + 1; // 跳过开头的'/'
    if (strlen(filename) == 0) return 0; // 根目录
    
    // 读取根目录inode
    struct inode root;
    if (read_inode(0, &root) < 0) return INVALID_FD;
    
    // 在根目录的数据块中查找
    uint8_t block_data[BLOCK_SIZE];
    for (int i = 0; i < 12; i++) {
        if (root.direct[i] == 0) break;
        
        if (read_block(root.direct[i], block_data) < 0) continue;
        
        int entries_per_block = BLOCK_SIZE / sizeof(struct dirent);
        for (int j = 0; j < entries_per_block; j++) {
            struct dirent *ent = (struct dirent *)block_data + j;
            if (ent->inode != 0 && strcmp(ent->name, filename) == 0) {
                return ent->inode;
            }
        }
    }
    
    return INVALID_FD;
}

int write_inode(uint32_t inode_num, struct inode *node) {
    // 计算 inode 所在的块号和偏移量
    uint32_t block_num = INODE_TABLE_POS + (inode_num * sizeof(struct inode)) / BLOCK_SIZE;
    uint32_t offset = (inode_num * sizeof(struct inode)) % BLOCK_SIZE;
    
    // 读取整个块
    uint8_t block[BLOCK_SIZE];
    if (read_block(block_num, block) < 0) {
        return -1;
    }
    
    // 将 inode 数据复制到块中的正确位置
    memcpy(block + offset, node, sizeof(struct inode));
    
    // 写回块
    if (write_block(block_num, block) < 0) {
        return -1;
    }
    
    return 0;
}

int read_inode(uint32_t inode_num, struct inode *node) {
    // 计算 inode 所在的块号和偏移量
    uint32_t block_num = INODE_TABLE_POS + (inode_num * sizeof(struct inode)) / BLOCK_SIZE;
    uint32_t offset = (inode_num * sizeof(struct inode)) % BLOCK_SIZE;
    
    // 读取整个块
    uint8_t block[BLOCK_SIZE];
    if (read_block(block_num, block) < 0) {
        return -1;
    }
    
    // 从块中提取 inode 数据
    memcpy(node, block + offset, sizeof(struct inode));
    
    return 0;
}

int add_dirent_to_parent(uint32_t parent_ino, struct dirent *new_ent) {
    struct inode parent;
    if (read_inode(parent_ino, &parent) < 0) return -1;
    
    uint8_t block_data[BLOCK_SIZE];
    
    // 在直接块中寻找空闲的目录项位置
    for (int i = 0; i < 12; i++) {
        if (parent.direct[i] == 0) {
            // 需要分配新块
            parent.direct[i] = allocate_block();
            if (parent.direct[i] == INVALID_FD) return -1;
            
            // 初始化新块为全0
            memset(block_data, 0, BLOCK_SIZE);
            if (write_block(parent.direct[i], block_data) < 0) return -1;
            
            parent.blocks++;
            parent.size += BLOCK_SIZE;
        }
        
        // 读取块数据
        if (read_block(parent.direct[i], block_data) < 0) continue;
        
        // 在块中寻找空闲目录项
        int entries_per_block = BLOCK_SIZE / sizeof(struct dirent);
        for (int j = 0; j < entries_per_block; j++) {
            struct dirent *ent = (struct dirent *)block_data + j;
            if (ent->inode == 0) {
                // 找到空闲位置，写入新目录项
                memcpy(ent, new_ent, sizeof(struct dirent));
                
                // 写回块
                if (write_block(parent.direct[i], block_data) < 0) return -1;
                
                // 更新父目录inode
                parent.mtime = time(NULL);
                if (write_inode(parent_ino, &parent) < 0) return -1;
                
                return 0;
            }
        }
    }
    
    return -1; // 没有找到空闲位置
}

uint32_t find_dirent(uint32_t dir_ino, const char *filename) {
    struct inode dir_node;
    if (read_inode(dir_ino, &dir_node) < 0) return INVALID_FD;
    
    uint8_t block_data[BLOCK_SIZE];
    
    // 搜索直接块
    for (int i = 0; i < 12; i++) {
        if (dir_node.direct[i] == 0) continue;
        
        if (read_block(dir_node.direct[i], block_data) < 0) continue;
        
        int entries_per_block = BLOCK_SIZE / sizeof(struct dirent);
        for (int j = 0; j < entries_per_block; j++) {
            struct dirent *ent = (struct dirent *)block_data + j;
            if (ent->inode != 0 && strcmp(ent->name, filename) == 0) {
                return ent->inode;
            }
        }
    }
    
    return INVALID_FD;
}

// 文件定位函数
int fs_lseek(int fd, off_t offset, int whence) {
    if (fd < 0 || fd >= MAX_OPEN_FILES || !fd_table[fd].used) {
        return -1;
    }
    
    struct inode node;
    if (read_inode(fd_table[fd].inode, &node) < 0) {
        return -1;
    }
    
    switch (whence) {
        case SEEK_SET: // 从文件开头
            if (offset < 0 || offset > node.size) return -1;
            fd_table[fd].pos = offset;
            break;
        case SEEK_CUR: // 从当前位置
            if (fd_table[fd].pos + offset < 0 || 
                fd_table[fd].pos + offset > node.size) return -1;
            fd_table[fd].pos += offset;
            break;
        case SEEK_END: // 从文件末尾
            if (node.size + offset < 0 || node.size + offset > node.size) return -1;
            fd_table[fd].pos = node.size + offset;
            break;
        default:
            return -1;
    }
    
    return fd_table[fd].pos;
}

/*---------主函数实现-------------*/

int disk_open(const char *filename) {
    disk_fd = open(filename, O_RDWR | O_CREAT, 0644);
    if (disk_fd < 0) {
        perror("Failed to open disk image");
        return -1;
    }
    return 0;
}
void disk_close() {
    if (disk_fd >= 0) {
        close(disk_fd);
        disk_fd = -1;
    }
}
int read_block(uint32_t block_num, void *buf) {
    if (block_num >= TOTAL_BLOCKS) {
        fprintf(stderr, "Block number out of range: %u\n", block_num);
        return -1;
    }
 
    off_t offset = block_num * BLOCK_SIZE;
    if (lseek(disk_fd, offset, SEEK_SET) != offset) {
        perror("lseek failed");
        return -1;
    }
 
    ssize_t bytes_read = read(disk_fd, buf, BLOCK_SIZE);
    if (bytes_read != BLOCK_SIZE) {
        perror("read failed");
        return -1;
    }
 
 return 0;
}

int write_block(uint32_t block_num, const void *buf) {
    if (block_num >= TOTAL_BLOCKS) {
        fprintf(stderr, "Block number out of range: %u\n", block_num);
        return -1;
    }
 
    off_t offset = block_num * BLOCK_SIZE;
    if (lseek(disk_fd, offset, SEEK_SET) != offset) {
        perror("lseek failed");
    return -1;
    }
 
    ssize_t bytes_written = write(disk_fd, buf, BLOCK_SIZE);
    if (bytes_written != BLOCK_SIZE) {
        perror("write failed");
        return -1;
    }
 return 0;
}

//格式化文件系统
int fs_format() {
    // 初始化超级块
    struct superblock sb = {
        .magic = 0xF0F0F0F0,     //文件系统魔数，用于识别文件系统类型
        .total_blocks = TOTAL_BLOCKS,
        .inode_blocks = INODE_BLOCKS,
        .data_blocks = DATA_BLOCKS,
        .free_blocks = DATA_BLOCKS,   //初始空闲
        .free_inodes = INODE_BLOCKS,  //初始空闲
        .root_inode = 0  // 根目录 inode 编号
    };
    write_block(SUPERBLOCK_POS, &sb);  // 写入磁盘第0块

    // 清空位图（位图用于跟踪数据块的分配状态）
    uint8_t *bitmap = calloc(BLOCK_SIZE, 1);  // 分配512字节内存并清零
    write_block(BITMAP_POS, bitmap);

    // 初始化 inode 表（全部清零）
    uint8_t zero[BLOCK_SIZE] = {0};
    for (int i = 0; i < INODE_BLOCKS; i++) {
        write_block(INODE_TABLE_POS + i, zero);
    }

    // 创建根目录 inode
    struct inode root_inode = {
        .mode = S_IFDIR | 0755,  // 目录类型，权限rwxr-xr-x
        .size = 0,
        .blocks = 0,
        .direct = {0},
        .indirect = 0,
        .double_indirect = 0,
        .ctime = time(NULL),
        .mtime = time(NULL)
    };
    write_inode(0, &root_inode);  // 将根目录inode写入0号inode

    free(bitmap);   // 释放位图内存
    return 0;
}

//挂载文化系统
int fs_mount() {
    // 读取超级块到内存中的全局变量sb
    read_block(SUPERBLOCK_POS, &sb);

    // 检查魔数
    if (sb.magic != 0xF0F0F0F0) {   //sb.magic：从超级块中读取的魔数字段
        fprintf(stderr, "Invalid filesystem\n");
        return -1;
    }

    // 读取位图到内存
     block_bitmap = malloc(BLOCK_SIZE);   //分配512字节内存用于位图
    if (!block_bitmap) {  //检查内存分配是否成功
        fprintf(stderr, "Memory allocation failed\n");
        return -1;
    }

     if (read_block(BITMAP_POS, block_bitmap) < 0) {  //从磁盘第1块读取位图数据
        free(block_bitmap);  //如果读取失败，释放之前分配的内存
        return -1;
    }

    // 初始化文件描述符表
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        fd_table[i].used = 0;       //标记文件描述符为"未使用"
        fd_table[i].inode = INVALID_FD;    //设置文件描述符为无效值（-1）
        fd_table[i].pos = 0;
        fd_table[i].mode = 0;
    }

    printf("Filesystem mounted successfully\n");
    return 0;

    return 0;
}

//卸载文件系统
int fs_umount() {
    //  将位图写回磁盘
    write_block(BITMAP_POS, block_bitmap);

    //  将超级块写回磁盘
    write_block(SUPERBLOCK_POS, &sb);

    //  释放内存
    free(block_bitmap);
    block_bitmap = NULL;

    //  关闭所有打开的文件
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (fd_table[i].used) {  //检查描述符是否正在使用
            fs_close(i);  
        }
    }

    return 0;
}

//创建文件
int fs_create(const char *path) {
    //  检查路径有效性
    if (!path || strlen(path) == 0) return -1;
    
    //  解析路径，获取文件名和父目录
    char filename[MAX_FILENAME_LEN];
    char parent_path[MAX_FILENAME_LEN];
    if (parse_path(path, parent_path, filename) < 0) return -1;
    
    //  查找父目录inode
    uint32_t parent_ino = find_inode_by_path(parent_path);
    if (parent_ino == INVALID_FD) return -1;
    
    //  检查文件是否已存在
    if (find_dirent(parent_ino, filename) != INVALID_FD) {
        fprintf(stderr, "File already exists: %s\n", path);
        return -1;
    }

    //  分配一个 inode
    uint32_t ino = allocate_inode();
    if (ino == INVALID_FD) return -1;

    //  初始化 inode
    struct inode node = {
        .mode = S_IFREG | 0644,
        .size = 0,
        .blocks = 0,
        .direct = {0},
        .indirect = 0,
        .ctime = time(NULL),
        .mtime = time(NULL)
    };
    write_inode(ino, &node);

    //  在父目录中添加目录项
    struct dirent ent = {
        .inode = ino,
        .name = ""  // 数组不能直接赋值，需要strcpy
    };
    strncpy(ent.name, filename, MAX_FILENAME_LEN - 1);

     if (add_dirent_to_parent(parent_ino, &ent) < 0) {
        free_inode(ino);  // 回滚：创建失败时释放inode
        return -1;
    }
    
    return 0;
}

//打开文件
int fs_open(const char *path, int mode) {
    //  查找路径对应的 inode
    if (!path) return -1;   //参数检查
    uint32_t ino = find_inode_by_path(path);
    if (ino == INVALID_FD) return -1;     //查找路径对应的inode

     //  检查文件类型和权限
    struct inode node;
    if (read_inode(ino, &node) < 0) return -1;
    
    if (!S_ISREG(node.mode)) {  // 只能打开普通文件
        fprintf(stderr, "Not a regular file: %s\n", path);
    }
    
    //  检查权限
    if ((mode & O_WRONLY) && !(node.mode & 0222)) {
        fprintf(stderr, "No write permission: %s\n", path);
        return -1;
    }

    //  分配一个文件描述符
    int fd = -1;
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (!fd_table[i].used) {
            fd = i;
            break;
        }
    }
    if (fd == -1){
        fprintf(stderr, "No available file descriptors\n");
        return -1;
    }

    //  初始化 fd_table[fd]
    fd_table[fd].used = 1;
    fd_table[fd].inode = ino;
    fd_table[fd].pos = 0;
    fd_table[fd].mode = mode;

    return fd;
}

//关闭文件
int fs_close(int fd) {
    if (!fd_table[fd].used) return -1;
    fd_table[fd].used = 0;
    return 0;
}

//读文件
int fs_read(int fd, void *buf, size_t count) {
    if (!fd_table[fd].used) return -1;

    struct inode node;
    read_inode(fd_table[fd].inode, &node);

    // 计算可读字节数
    size_t remain = node.size - fd_table[fd].pos;
    if (count > remain) count = remain;
    if (count == 0) return 0;  // 已到文件末尾

     size_t bytes_read = 0;
    uint8_t *buffer = (uint8_t*)buf;
    
    while (bytes_read < count) {
        //  计算当前读取位置所在的块
        uint32_t logical_block = (fd_table[fd].pos + bytes_read) / BLOCK_SIZE;
        uint32_t block_offset = (fd_table[fd].pos + bytes_read) % BLOCK_SIZE;
        
        //  根据inode的指针结构找到物理块号
        uint32_t phys_block = get_physical_block(&node, logical_block);
        if (phys_block == INVALID_FD) break;
        
        //  读取整个块到临时缓冲区
        uint8_t block_data[BLOCK_SIZE];
        if (read_block(phys_block, block_data) < 0) break;
        
        //  计算本次可读取的字节数
        size_t bytes_in_block = BLOCK_SIZE - block_offset;
        size_t bytes_remaining = count - bytes_read;
        size_t bytes_to_copy = (bytes_in_block < bytes_remaining) ? bytes_in_block : bytes_remaining;
        
        //  复制数据到用户缓冲区
        memcpy(buffer + bytes_read, block_data + block_offset, bytes_to_copy);
        bytes_read += bytes_to_copy;
    }

    // 更新读取位置
    fd_table[fd].pos += bytes_read;
    return bytes_read;
}

//写文件
int fs_write(int fd, const void *buf, size_t count) {
    if (!fd_table[fd].used) return -1;

    struct inode node;
    if (read_inode(fd_table[fd].inode, &node) < 0) return -1;

    size_t bytes_written = 0;
    const uint8_t *buffer = (const uint8_t*)buf;

    while (bytes_written < count) {
        //  计算当前写入位置所在的块
        uint32_t logical_block = (fd_table[fd].pos + bytes_written) / BLOCK_SIZE;
        uint32_t block_offset = (fd_table[fd].pos + bytes_written) % BLOCK_SIZE;
        
        //  获取或分配物理块
        uint32_t phys_block = get_physical_block(&node, logical_block);
        if (phys_block == INVALID_FD) {
            // 需要分配新块
            phys_block = allocate_block();
            if (phys_block == INVALID_FD) break; // 磁盘空间不足
            set_physical_block(&node, logical_block, phys_block);
            node.blocks++;
        }
        
        //  读取现有块数据（如果是部分写入）
        uint8_t block_data[BLOCK_SIZE];
        if (read_block(phys_block, block_data) < 0) break;
        
        //  计算本次可写入的字节数
        size_t bytes_in_block = BLOCK_SIZE - block_offset;
        size_t bytes_remaining = count - bytes_written;
        size_t bytes_to_write = (bytes_in_block < bytes_remaining) ? bytes_in_block : bytes_remaining;
        
        //  复制数据到块缓冲区
        memcpy(block_data + block_offset, buffer + bytes_written, bytes_to_write);
        
        //  写回块到磁盘
        if (write_block(phys_block, block_data) < 0) break;
        
        bytes_written += bytes_to_write;
    }

    // 只有在实际写入成功后更新元数据
    if (bytes_written > 0) {
        // 更新文件大小（可能比预期小，如果磁盘满了）
        size_t new_size = fd_table[fd].pos + bytes_written;
        if (new_size > node.size) {
            node.size = new_size;
        }
        node.mtime = time(NULL);
        if (write_inode(fd_table[fd].inode, &node) < 0) {
            return -1;
        }
        
        fd_table[fd].pos += bytes_written;
    }
    
    return bytes_written;
}

//删除文件
int fs_unlink(const char *path) {
    //  参数检查
    if (!path || strlen(path) == 0) return -1;
    
    //  解析路径，找到文件名和父目录
    char filename[MAX_FILENAME_LEN];
    char parent_path[MAX_FILENAME_LEN];
    if (parse_path(path, parent_path, filename) < 0) return -1;
    
    //  找到文件的inode
    uint32_t ino = find_inode_by_path(path);
    if (ino == INVALID_FD) return -1;
    
    //  找到父目录的inode
    uint32_t parent_ino = find_inode_by_path(parent_path);
    if (parent_ino == INVALID_FD) return -1;
    
    //  从父目录中移除目录项
    if (remove_dirent_from_parent(parent_ino, filename) < 0) {
        return -1;
    }
    
    //  释放inode和数据块（减少引用计数）
    struct inode node;
    if (read_inode(ino, &node) == 0) {
        // 如果是硬链接，可能需要检查链接计数
        // 这里简化：直接释放
        free_inode(ino);
    }
    
    return 0;
}

//从目录中移除目录项
int remove_dirent(uint32_t dir_ino, const char *filename) {
    struct inode dir_node;
    if (read_inode(dir_ino, &dir_node) < 0) return -1;
    
    uint8_t block_data[BLOCK_SIZE];
    int found = 0;
    
    // 搜索直接块
    for (int i = 0; i < 12 && !found; i++) {
        if (dir_node.direct[i] == 0) continue;
        
        if (read_block(dir_node.direct[i], block_data) < 0) continue;
        
        int entries_per_block = BLOCK_SIZE / sizeof(struct dirent);
        for (int j = 0; j < entries_per_block; j++) {
            struct dirent *ent = (struct dirent *)block_data + j;
            
            if (ent->inode != 0 && strcmp(ent->name, filename) == 0) {
                // 找到目标目录项，标记为删除
                ent->inode = 0;
                memset(ent->name, 0, MAX_FILENAME_LEN);
                found = 1;
                
                // 写回修改后的块
                if (write_block(dir_node.direct[i], block_data) < 0) return -1;
                break;
            }
        }
    }
    
    // 如果没找到，搜索间接块
    if (!found && dir_node.indirect != 0) {
        uint32_t indirect_blocks[BLOCK_SIZE / sizeof(uint32_t)];
        if (read_block(dir_node.indirect, indirect_blocks) == 0) {
            for (int i = 0; i < BLOCK_SIZE / sizeof(uint32_t) && !found; i++) {
                if (indirect_blocks[i] == 0) continue;
                
                if (read_block(indirect_blocks[i], block_data) < 0) continue;
                
                int entries_per_block = BLOCK_SIZE / sizeof(struct dirent);
                for (int j = 0; j < entries_per_block; j++) {
                    struct dirent *ent = (struct dirent *)block_data + j;
                    
                    if (ent->inode != 0 && strcmp(ent->name, filename) == 0) {
                        ent->inode = 0;
                        memset(ent->name, 0, MAX_FILENAME_LEN);
                        found = 1;
                        
                        if (write_block(indirect_blocks[i], block_data) < 0) return -1;
                        break;
                    }
                }
                if (found) break;
            }
        }
    }
    
    return found ? 0 : -1;
}

//inode释放函数
void free_inode(uint32_t inode_num) {
    struct inode node;
    if (read_inode(inode_num, &node) < 0) return;
    
    //  释放所有数据块
    // 直接块
    for (int i = 0; i < 12; i++) {
        if (node.direct[i] != 0) {
            free_block(node.direct[i]);
            node.direct[i] = 0;
        }
    }
    
    // 一级间接块
    if (node.indirect != 0) {
        uint32_t indirect_blocks[BLOCK_SIZE / sizeof(uint32_t)];
        if (read_block(node.indirect, indirect_blocks) == 0) {
            for (int i = 0; i < BLOCK_SIZE / sizeof(uint32_t); i++) {
                if (indirect_blocks[i] != 0) {
                    free_block(indirect_blocks[i]);
                }
            }
        }
        free_block(node.indirect);
        node.indirect = 0;
    }
    
    // 二级间接块（略，可根据需要实现）
    if (node.double_indirect != 0) {
        // 实现类似的递归释放逻辑
        free_block(node.double_indirect);
        node.double_indirect = 0;
    }
    
    //  清空inode本身
    struct inode zero_inode = {0};
    if (write_inode(inode_num, &zero_inode) == 0) {
        // 3. 更新超级块统计信息
        sb.free_inodes++;
        sb.free_blocks += node.blocks; // 假设node.blocks记录了总块数
        
        printf("Freed inode %u, blocks: %u\n", inode_num, node.blocks);
    }
}

//块与 inode 分配/释放函数
uint32_t allocate_block() {
    for (int i = 0; i < DATA_BLOCKS; i++) {
        if (!(block_bitmap[i / 8] & (1 << (i % 8)))) {
            block_bitmap[i / 8] |= (1 << (i % 8));
            sb.free_blocks--;
            return DATA_REGION_POS + i;
        }
    }
    return INVALID_FD;
}

void free_block(uint32_t block_num) {
    int index = block_num - DATA_REGION_POS;
    block_bitmap[index / 8] &= ~(1 << (index % 8));
    sb.free_blocks++;
}

uint32_t allocate_inode() {
    for (int i = 0; i < INODE_BLOCKS; i++) {
        struct inode node;
        read_inode(i, &node);
        if (node.mode == 0) {  // 未使用
            sb.free_inodes--;
            return i;
        }
    }
    return INVALID_FD;
}

// 根据逻辑块号找到物理块号
uint32_t get_physical_block(struct inode *node, uint32_t logical_block) {
    if (logical_block < 12) {
        // 直接指针
        return node->direct[logical_block];
    } else if (logical_block < 12 + BLOCK_SIZE/sizeof(uint32_t)) {
        // 一级间接指针
        uint32_t indirect_blocks[BLOCK_SIZE/sizeof(uint32_t)];
        read_block(node->indirect, indirect_blocks);
        return indirect_blocks[logical_block - 12];
    } else {
        // 二级间接指针（略）
        return INVALID_FD;
    }
}

// 设置逻辑块号对应的物理块号
int set_physical_block(struct inode *node, uint32_t logical_block, uint32_t phys_block) {
    if (logical_block < 12) {
        // 直接指针
        node->direct[logical_block] = phys_block;
        return 0;
    } else if (logical_block < 12 + BLOCK_SIZE/sizeof(uint32_t)) {
        // 一级间接指针
        if (node->indirect == 0) {
            node->indirect = allocate_block();
            if (node->indirect == INVALID_FD) return -1;
        }
        uint32_t indirect_blocks[BLOCK_SIZE/sizeof(uint32_t)];
        read_block(node->indirect, indirect_blocks);
        indirect_blocks[logical_block - 12] = phys_block;
        write_block(node->indirect, indirect_blocks);
        return 0;
    } else {
        // 二级间接指针（略）
        return -1;
    }
}

// 从父目录中移除目录项
int remove_dirent_from_parent(uint32_t parent_ino, const char *filename) {
    struct inode parent;
    if (read_inode(parent_ino, &parent) < 0) return -1;
    
    // 读取目录数据
    uint8_t dir_data[BLOCK_SIZE];
    // 需要遍历目录的所有数据块来找到并移除该目录项
    
    for (int i = 0; i < 12; i++) { // 遍历直接块
        if (parent.direct[i] == 0) continue;
        
        if (read_block(parent.direct[i], dir_data) < 0) continue;
        
        // 在当前块中查找并移除目录项
        int entries_per_block = BLOCK_SIZE / sizeof(struct dirent);
        for (int j = 0; j < entries_per_block; j++) {
            struct dirent *ent = (struct dirent*)dir_data + j;
            if (ent->inode != 0 && strcmp(ent->name, filename) == 0) {
                // 找到目标目录项，标记为删除
                ent->inode = 0;
                ent->name[0] = '\0';
                
                // 写回修改后的目录数据
                if (write_block(parent.direct[i], dir_data) < 0) return -1;
                return 0;
            }
        }
    }
    
    return -1; // 未找到目录项
}

