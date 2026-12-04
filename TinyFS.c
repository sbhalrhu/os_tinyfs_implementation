#include <string.h>
#include <stdlib.h>

#include "TinyFS.h"
#include "libDisk.h"
#include "tinyFS_errno.h"

#define SUPERBLOCK 1
#define INODE 2
#define FILE_EXTENT 3
#define FREE_BLOCK 4
#define MAGIC_NUMBER 0x44
#define MAX_BLOCKS 256
#define EXTENT_DATA_SIZE 252

/*only one filesystem can be mounted at a time*/
static int mounted_disk = -1;

/*each open call gets its own descriptor and file position*/
struct open_file {
    int descriptor;
    int inode_block;
    int position;
    struct open_file *next;
};

/*create linked list of open files with head node named open_file*/
static struct open_file *open_files = NULL;

/*helper function to create an inode in the first free block and advance the free list*/
static int create_inode(char *name, int *inode_number) {
    unsigned char superblock[BLOCKSIZE];
    unsigned char free_block[BLOCKSIZE];
    unsigned char inode[BLOCKSIZE];
    int block_count;
    int first_free;

    /*read block 0 (superblock) superblock variable.
     *test that it was successfully read*/
    if (readBlock(mounted_disk, 0, superblock) < 0) {
        return ERROR_READ;
    }




    /*SUPERBLOCK FORMAT:
    byte 0: block type (SUPERBLOCK)
    byte 1: magic number

    bytes 4-5: block count, big-endian (2 bytes so we can support MAX_BLOCKS = 256)

    byte 6: first free block (head of the linked list of free blocks)
    byte 7: root inode block number
    all other bytes are empty.
    */

    /*INODE FORMAT:
    *byte 0: block type (INODE)
    *byte 1: magic number
    *bytes 4-12: filename (up to 8 alphanumeric characters, plus a zero byte as a terminator)
    *bytes 13-16: file size in bytes (4 bytes, big-endian)
    *byte 17: block number of the file's FIRST DATA BLOCK. 
        if byte 17 = 0, the file has no data blocks yet.
    *bytes 18-255: unused, initialized to zero.
    *
    */


    block_count = (superblock[4] << 8) | superblock[5];
    first_free = superblock[6];
    /*check that there is a free block available*/
    if (first_free == 0) {
        return ERROR_DISK_FULL;
    }
    /*check that block count is within bounds*/
    if (block_count < 1 || block_count > MAX_BLOCKS || first_free >= block_count) {
        return ERROR_INVALID_FORMAT;
    }
    /*check that mounted disk is valid*/
    if (readBlock(mounted_disk, first_free, free_block) < 0) {
        return ERROR_READ;
    }
    /*check predefined free block data (see assignment spec)*/
    if (free_block[0] != FREE_BLOCK || free_block[1] != MAGIC_NUMBER ||
        free_block[2] >= block_count || free_block[2] == first_free) {
        return ERROR_INVALID_FORMAT;
    }

    /*initialize inode to be all 0s, then fill in specified details including filename*/
    memset(inode, 0, BLOCKSIZE);
    inode[0] = INODE;
    inode[1] = MAGIC_NUMBER;
    memcpy(&inode[4], name, strlen(name));
    /*write the inode data to the first free block. check success.*/
    if (writeBlock(mounted_disk, first_free, inode) < 0) {
        return ERROR_WRITE;
    }
    /*set free block indicator in superblock to next free block (traverse list)*/
    superblock[6] = free_block[2];
    /*if updating the superblock fails, try to undo the change and free the block back up*/
    if (writeBlock(mounted_disk, 0, superblock) < 0) {
        writeBlock(mounted_disk, first_free, free_block);
        return ERROR_WRITE;
    }

    /*set inode number to the block number of the created inode*/
    *inode_number = first_free;
    return 0;
}

/*Create a blank TinyFS of size nBytes on the disk filename*/
int tfs_mkfs(char *filename, int nBytes) {
    unsigned char block[BLOCKSIZE];
    int block_count;
    int disk;

    /*test argument validity*/
    if (filename == NULL || nBytes < 2 * BLOCKSIZE || nBytes / BLOCKSIZE > MAX_BLOCKS) {
        return ERROR_INVALID_ARGUMENT;
    }

    block_count = nBytes / BLOCKSIZE;

    /*test that disk was opened successfully*/
    disk = openDisk(filename, nBytes);
    if (disk < 0) {
        return ERROR_OPEN;
    }

    /*block 0 is the superblock and block 1 is the root inode*/
    memset(block, 0, BLOCKSIZE);
    block[0] = SUPERBLOCK;
    block[1] = MAGIC_NUMBER;
    block[4] = (block_count >> 8) & 0xff;
    block[5] = block_count & 0xff;
    if (block_count > 2) {
        block[6] = 2;
    }
    block[7] = 1;
    if (writeBlock(disk, 0, block) < 0) {
        closeDisk(disk);
        return ERROR_WRITE;
    }

    /*initialize the root inode; files are still found by scanning blocks*/
    memset(block, 0, BLOCKSIZE);
    block[0] = INODE;
    block[1] = MAGIC_NUMBER;
    if (writeBlock(disk, 1, block) < 0) {
        closeDisk(disk);
        return ERROR_WRITE;
    }

    /*initialize the remaining blocks as a linked list of free blocks*/
    for (int i = 2; i < block_count; i++) {
        memset(block, 0, BLOCKSIZE);
        block[0] = FREE_BLOCK;
        block[1] = MAGIC_NUMBER;
        if (i + 1 < block_count) {
            block[2] = i + 1;
        }
        /*test that the block can be written to properly. 
         otherwise, close the disk and the file system.
        */
        if (writeBlock(disk, i, block) < 0) {
            closeDisk(disk);
            return ERROR_WRITE;
        }
    }

    /*check that the disk was closed successfully*/
    if (closeDisk(disk) < 0) {
        return ERROR_CLOSE;
    }
    return 0;
}

/*Mount a disk (represented by a file) to have the file system implemented in.*/
int tfs_mount(char *diskname) {
    unsigned char block[BLOCKSIZE];
    int disk;

    /*check to see if the static variable is already initialized*/
    if (mounted_disk >= 0) {
        return ERROR_ALREADY_MOUNTED;
    }
    /*test argument validity*/
    if (diskname == NULL) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*test that the disk was opened successfully*/
    disk = openDisk(diskname, 0);
    if (disk < 0) {
        return ERROR_OPEN;
    }

    /*check that block 0 opens properly and is a valid superblock*/
    if (readBlock(disk, 0, block) < 0) {
        closeDisk(disk);
        return ERROR_READ;
    }
    if (block[0] != SUPERBLOCK || block[1] != MAGIC_NUMBER) {
        closeDisk(disk);
        return ERROR_INVALID_FORMAT;
    }

    /*update static variable storing mounted disk*/
    mounted_disk = disk;
    return 0;
}

/*Unmount a disk. Free all allocated resources.*/
int tfs_unmount(void) {
    struct open_file *current;

    /*verify that there is a disk mounted*/
    if (mounted_disk < 0) {
        return ERROR_NOT_MOUNTED;
    }

    /*close the mounted disk and reset the static variable*/
    if (closeDisk(mounted_disk) < 0) {
        return ERROR_CLOSE;
    }
    mounted_disk = -1;

    /*free all open-file entries*/
    while (open_files != NULL) {
        current = open_files;
        open_files = open_files->next;
        free(current);
    }
    return 0;
}

/*open a file and add it to the open file entries list*/
fileDescriptor tfs_openFile(char *name) {
    unsigned char block[BLOCKSIZE];
    struct open_file *entry;
    struct open_file *current;
    int block_count;
    int root_inode;
    int inode_number = 0;
    int descriptor = 0;
    int result;
    size_t length;

    /*check that a disk is mounted*/
    if (mounted_disk < 0) {
        return ERROR_NOT_MOUNTED;
    }

    /*check argument validity*/
    if (name == NULL) {
        return ERROR_INVALID_ARGUMENT;
    }
    length = strlen(name);
    if (length == 0 || length > 8) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*file names may contain only letters and numbers so check that the characters are valid*/
    for (size_t i = 0; i < length; i++) {
        if (!((name[i] >= 'a' && name[i] <= 'z') ||
              (name[i] >= 'A' && name[i] <= 'Z') ||
              (name[i] >= '0' && name[i] <= '9'))) {
            return ERROR_INVALID_ARGUMENT;
        }
    }

    /*allocate the open file (table) entry before creating a file on disk*/
    entry = malloc(sizeof(struct open_file));
    if (entry == NULL) {
        return ERROR_NO_MEMORY;
    }
    if (readBlock(mounted_disk, 0, block) < 0) {
        free(entry);
        return ERROR_READ;
    }
    block_count = (block[4] << 8) | block[5];
    root_inode = block[7];
    if (block_count < 1 || block_count > MAX_BLOCKS) {
        free(entry);
        return ERROR_INVALID_FORMAT;
    }

    /*scan file inodes, skipping the root inode*/
    for (int i = 1; i < block_count; i++) {
        if (i == root_inode) {
            continue;
        }
        if (readBlock(mounted_disk, i, block) < 0) {
            free(entry);
            return ERROR_READ;
        }
        if (block[0] == INODE && block[1] == MAGIC_NUMBER &&
            memcmp(&block[4], name, length) == 0 && block[4 + length] == 0) {
            inode_number = i;
            break;
        }
    }
    /*if no existing inode is found, create a new one*/
    if (inode_number == 0) {
        result = create_inode(name, &inode_number);
        if (result < 0) {
            free(entry);
            return result;
        }
    }

    /*find the next available descriptor number and assign it to the current entry in the open file list*/
    current = open_files;
    while (current != NULL) {
        if (current->descriptor == descriptor) {
            descriptor++;
            current = open_files;
        } else {
            current = current->next;
        }
    }

    /*initialize open file entry*/
    entry->descriptor = descriptor;
    entry->inode_block = inode_number;
    entry->position = 0;
    entry->next = open_files;
    open_files = entry;
    return descriptor;
}

/*close a given file*/
int tfs_closeFile(fileDescriptor FD) {
    struct open_file *current = open_files;
    struct open_file *previous = NULL;

    /*check that a disk is mounted*/
    if (mounted_disk < 0) {
        return ERROR_NOT_MOUNTED;
    }

    /*unlink the current entry from the list, then free its memory*/
    while (current != NULL) {
        if (current->descriptor == FD) {
            if (previous == NULL) {
                open_files = current->next;
            } else {
                previous->next = current->next;
            }
            free(current);
            return 0;
        }
        previous = current;
        current = current->next;
    }
    /*should return within while loop. otherwise, error*/
    return ERROR_BAD_DESCRIPTOR;
}

/*read a byte from a file into a buffer*/
int tfs_readByte(fileDescriptor FD, char *buffer) {
    struct open_file *entry;
    unsigned char inode[BLOCKSIZE];
    unsigned char block[BLOCKSIZE];
    unsigned int size;
    int block_number;
    int block_index;

    if (mounted_disk < 0) {
        return ERROR_NOT_MOUNTED;
    }
    if (buffer == NULL) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*find the open file corresponding to the given descriptor*/
    entry = open_files;
    while (entry != NULL && entry->descriptor != FD) {
        entry = entry->next;
    }
    if (entry == NULL) {
        return ERROR_BAD_DESCRIPTOR;
    }
    if (readBlock(mounted_disk, entry->inode_block, inode) < 0) {
        return ERROR_READ;
    }
    if (inode[0] != INODE || inode[1] != MAGIC_NUMBER) {
        return ERROR_INVALID_FORMAT;
    }

    /*file size is stored in four big-endian bytes, allows for some futureproofing*/
    size = ((unsigned int)inode[13] << 24) | ((unsigned int)inode[14] << 16) |
           ((unsigned int)inode[15] << 8) | (unsigned int)inode[16];
    
    /*check that the position is within the file bounds*/
    if ((unsigned int)entry->position >= size) {
        return ERROR_EOF;
    }

    /*follow the data block chain to the block containing the current position*/
    block_number = inode[17];
    block_index = entry->position / EXTENT_DATA_SIZE;
    for (int i = 0; i <= block_index; i++) {
        if (block_number == 0) {
            return ERROR_INVALID_FORMAT;
        }
        if (readBlock(mounted_disk, block_number, block) < 0) {
            return ERROR_READ;
        }
        if (block[0] != FILE_EXTENT || block[1] != MAGIC_NUMBER) {
            return ERROR_INVALID_FORMAT;
        }
        block_number = block[2];
    }

    /*read the byte at the current position and increment the position*/
    *buffer = block[4 + entry->position % EXTENT_DATA_SIZE];
    entry->position++;
    return 0;
}

/*change the position within a file to a given offset.
 *effectively seeking out a specific byte and setting current position within a file to that value.
*/
int tfs_seek(fileDescriptor FD, int offset) {
    struct open_file *entry;

    /*check argument validity*/
    if (mounted_disk < 0) {
        return ERROR_NOT_MOUNTED;
    }
    if (offset < 0) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*find the open file corresponding to the given descriptor*/
    entry = open_files;
    while (entry != NULL && entry->descriptor != FD) {
        entry = entry->next;
    }
    if (entry == NULL) {
        return ERROR_BAD_DESCRIPTOR;
    }

    /*set the file position to the offset*/
    entry->position = offset;
    return 0;
}

/*these functions are not implemented yet*/
int tfs_writeFile(fileDescriptor FD, char *buffer, int size) {
    (void)FD;
    (void)buffer;
    (void)size;
    return ERROR_NOT_IMPLEMENTED;
}

int tfs_deleteFile(fileDescriptor FD) {
    (void)FD;
    return ERROR_NOT_IMPLEMENTED;
}
