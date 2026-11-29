#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <signal.h>
#include <sys/ioctl.h>
#include "message_slot.h"

int main(int argc, char *argv[]){
    if (argc !=5){
        errno = EINVAL;
        perror("Usage: <executable> <device_path> <channel_id> <cen> <message>\n");
        return 1;
    }
    long channel_id;
    long censorship_mode;
    int fd;
    char* filepath = argv[1];
    sscanf(argv[2], "%ld", &channel_id);
    sscanf(argv[3], "%ld", &censorship_mode);
    char* message = argv[4];

    if ((fd = open(filepath, O_RDWR)) < 0){
        perror("Failed to open device file");
        return 1;
    }
    if (ioctl(fd, MSG_SLOT_SET_CEN, censorship_mode) < 0){
    perror("Failed to set censorship mode via ioctl");
    return 1;
    }
    if (ioctl(fd, MSG_SLOT_CHANNEL, channel_id) < 0){
        perror("Failed to set channel id via ioctl");
        return 1;
    }
   if (write(fd, message, strlen(message)) < 0){
        perror("Failed to write message to device");
        return 1;
    }
    close(fd);
    return 0;
}