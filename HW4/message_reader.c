#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

# include<string.h>


void main(int argc, char **argv){
    if (argc !=3){
        errno = EINVAL;
        perror("Usage: %s <device_path> <channel_id>\n", argv[0]);
        return 1;
    }
    int fd;
    int read_bytes;
    char* message = malloc(sizeof(char) * 128);
    char* filepath = argv[1];
    int channel_id = atoi(argv[2]);
    if ((fd = open(filepath, O_RDWR)) < 0){
        perror("Failed to open device file: %s\n", filepath);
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
    for (int i = 0; i < read_bytes; i++){
        printf("%c", message[i]);
    }
    printf("\n");
    free(message);
    close(fd);
    return 0;
}