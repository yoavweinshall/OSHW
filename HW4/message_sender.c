#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <signal.h>

void main(int argc, char **argv[]){
    if (argc !=5){
        errno = EINVAL;
        perror("Usage: %s <device_path> <channel_id> <cen> <message>\n", argv[0]);
        return 1;
    }
    int fd;
    char* filepath = argv[1];
    int channel_id = atoi(argv[2]);
    int censorship_mode = atoi(argv[3]);
    char* message = argv[4];

    if ((fd = open(filepath, O_RDWR)) < 0){
        perror("Failed to open device file: %s\n", filepath);
        return 1;
    }

    if (ioctl(fd, MSG_SLOT_CHANNEL, channel_id) < 0){
        perror("Failed to set channel id via ioctl");
        return 1;
    }
    if (ioctl(fd, MESS_SLOT_SET_CEN, censorship_mode) < 0){
        perror("Failed to set censorship mode via ioctl");
        return 1;
    }
   if (write(fd, message, strlen(message)) < 0){
        perror("Failed to write message to device");
        return 1;
    }
    close(fd);
    return 0;
}