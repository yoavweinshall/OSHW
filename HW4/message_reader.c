#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
# include<string.h>
#include <sys/ioctl.h>
#include "message_slot.h"


int main(int argc, char *argv[]){
    if (argc !=3){
        errno = EINVAL;
        perror("Usage: <executable> <device_path> <channel_id>\n");
        return 1;
    }
    int fd;
    int read_bytes;
    long channel_id;
    char* message = malloc(sizeof(char) * 128);
    char* filepath = argv[1];
    sscanf(argv[2], "%ld", &channel_id);
    if ((fd = open(filepath, O_RDWR)) < 0){
        perror("Failed to open device file\n");
        return 1;
    }
    if (ioctl(fd, MSG_SLOT_CHANNEL, channel_id) < 0){
        perror("Failed to set channel id via ioctl");
        return 1;
    }
    if ((read_bytes = read(fd, message, 128)) < 0){
        perror("Failed to read message from device");
        return 1;
    }
    if (read_bytes == 0){
        perror("No message to read");
        return 1;
    }
    if (write(STDOUT_FILENO, message, read_bytes) < 0){
        perror("Failed to write message to stdout");
        return 1;
    }
    free(message);
    close(fd);
    return 0;
}