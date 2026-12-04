#define _POSIX_C_SOURCE 200809L

#include <fcntl.h>     // open() and flags such as O_RDONLY and O_RDWR
#include <unistd.h>    // close(), read(), write(), lseek(), ftruncate()
#include <sys/types.h> // types such as off_t
#include <sys/stat.h>  // fstat() and file permission constants
#include "libDisk.h"
#include "tinyFS_errno.h"

#define READ_WRITE_PERMS 0b110110110 /*rw-rw-rw-, enable read and write but not execute for everyone.*/
#define BLOCKSIZE 256

//need to pass buffers into readBlock and writeBlock that are BLOCKSIZE bytes long

int openDisk(char *filename, int nBytes) {
    /* Open a UNIX file.
     *param filename: The name of the file to open.
     *param nBytes: The number of bytes to use from the file to simulate a disk.
     *retval on success: the file descriptor of the opened file filename (non-negative integer).
     *retval on failure: a negative error code.
     * 
     * nBytes:
     * Use the first nBytes of the file to simulate a disk.
     * nBytes must be a multiple of BLOCKSIZE. If it is not, round it down to the next multiple of BLOCKSIZE.
     * If the next lowest multiple of BLOCKSIZE is less than BLOCKSIZE, return an error.
     * If nBytes > BLOCKSIZE and a file named filename already exists, overwrite the existing file's content.
     * If nBytes = 0, you are opening an existing disk. In this case, DO NOT OVERWRITE existing data.
     * If nBytes = 0 AND the file does not exist, return an error.
     * 
     * 
     * 
     */
    int disk;

    /*test arguments*/
    if (filename == NULL || nBytes < 0) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*test successful opening of disk file*/
    if (nBytes == 0) {
        disk = open(filename, O_RDWR);
        if (disk < 0) {
            return ERROR_OPEN;
        }
        return disk;
    }

    /*test that requested disk size is valid (within the size of one block)*/
    if (nBytes < BLOCKSIZE) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*if the disk file DOESN'T exist, create it.
    round disk size down to a multiple of BLOCKSIZE.
    use new disk size to create a new file.*/
    nBytes = nBytes - (nBytes % BLOCKSIZE);
    disk = open(filename, O_RDWR | O_CREAT | O_TRUNC, READ_WRITE_PERMS);
    if (disk < 0) {
        return ERROR_OPEN;
    }

    /*set the size of the disk file*/
    if (ftruncate(disk, (off_t)nBytes) < 0) {
        close(disk);
        return ERROR_OPEN;
    }

    return disk;
}

int closeDisk(int disk) {
    /* Close the UNIX file opened in openDisk.
     * param disk: the file descriptor of the open file to be closed.
     * retval on success: 0
     * retval on failure: a negative error code.
     */
    if (close(disk) < 0) {
        return ERROR_CLOSE;
    }
    return 0;
}

int readBlock(int disk, int bNum, void *block) {
    /* Read data from a block on the disk.
     *
     *param disk: the number of the disk to be read from.
     *param bNum: the logical block within that disk to be read from.
     *param *block: a pointer to a buffer where the data we read from disk is copied to.
     *retval on success: 0
     *retval on failure: a negative error code.
     *
     *
     * Read an entire block (size BLOCKSIZE) from the open disk (disk) and copy it into the buffer (block).
     * 
     * block must be at least BLOCKSIZE bytes long.
     * bNum is the logical block number to be read. 
     * 
     * LOGICAL TO PHYSICAL BLOCK TRANSLATION:
     * bNum * BLOCKSIZE is the offset in bytes from the beginning of the disk.
     * 
     * If the disk is unavailable (it has not been opened), return an error.
     * 
     */

    /*use struct stat to go with fstat and feed file metadata into the variable.*/
    struct stat disk_info;
    off_t offset;
    ssize_t bytes_read;

    /*test argument validity*/
    if (bNum < 0 || block == NULL) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*test that the file exists*/
    if (fstat(disk, &disk_info) < 0) {
        return ERROR_READ;
    }

    /*check that the requested block size is within the disk size*/
    if (disk_info.st_size < BLOCKSIZE ||
        (off_t)bNum > (disk_info.st_size - BLOCKSIZE) / BLOCKSIZE) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*read bNum blocks from the disk into block*/
    offset = (off_t)bNum * BLOCKSIZE;
    bytes_read = pread(disk, block, BLOCKSIZE, offset);
    if (bytes_read != BLOCKSIZE) {
        return ERROR_READ;
    }

    return 0;
}

int writeBlock(int disk, int bNum, void *block) {

    /* Write data to a block on the disk.
     *
     * param disk: the number of the disk to be written to.
     * param bNum: the logical block within that disk to be written to.
     * param *block: a pointer to a buffer containing the data to be written to the disk.
     * retval on success: 0
     * retval on failure: a negative error code.
     *
     * block must be BLOCKSIZE bytes long.
     * LOGICAL TO PHYSICAL BLOCK TRANSLATION is the same as readBlock.
     *
     *
     */
    
    /*use struct stat to go with fstat and feed file metadata into the variable.*/
    struct stat disk_info;
    off_t offset;
    ssize_t bytes_written;

    /*test argument validity*/
    if (bNum < 0 || block == NULL) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*test that the file exists*/
    if (fstat(disk, &disk_info) < 0) {
        /*using ERROR_WRITE, it did not open properly though so ERROR_OPEN would be accurate too. */
        return ERROR_WRITE;
    }

    /*check that the requested block fits within the disk size*/
    if (disk_info.st_size < BLOCKSIZE ||
        (off_t)bNum > (disk_info.st_size - BLOCKSIZE) / BLOCKSIZE) {
        return ERROR_INVALID_ARGUMENT;
    }

    /*write a block at the given offset and verify that a full block was written*/
    offset = (off_t)bNum * BLOCKSIZE;
    bytes_written = pwrite(disk, block, BLOCKSIZE, offset);
    if (bytes_written != BLOCKSIZE) {
        return ERROR_WRITE;
    }

    return 0;

}
