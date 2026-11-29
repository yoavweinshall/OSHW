// Declare what kind of code we want
// from the header files. Defining __KERNEL__
// and MODULE allows us to access kernel-level
// code not usually available to userspace programs.
#undef __KERNEL__
#define __KERNEL__
#undef MODULE
#define MODULE


#include <linux/kernel.h>   /* We're doing kernel work */
#include <linux/module.h>   /* Specifically, a module */
#include <linux/fs.h>       /* for register_chrdev */
#include <linux/uaccess.h>  /* for get_user and put_user */
#include <linux/string.h>   /* for memset. NOTE - not string.h!*/
#include <linux/slab.h>

MODULE_LICENSE("GPL");

//Our custom definitions of IOCTL operations
#include "message_slot.h"

static struct slot_device* slot_devices[256] = {NULL};


struct channel_node {
  unsigned long channel_id;
  int has_message;
  unsigned int message_length;
  char* message;
  struct channel_node* next;
};

struct slot_device {
  struct channel_node* channels;
};

struct fd_data {
  struct slot_device* slot_dev;
  unsigned int minor;
  int encryption_flag;
  struct channel_node* current_channel;
};

//================== DEVICE FUNCTIONS ===========================
static int device_open(struct inode* inode, struct file*  file) {
  if(!(file->private_data = kmalloc(sizeof(struct fd_data), GFP_KERNEL))) {
    return -ENOMEM;
  }
  ((struct fd_data*)file->private_data)->minor = iminor(inode);
  ((struct fd_data*)file->private_data)->current_channel = NULL;
  ((struct fd_data*)file->private_data)->encryption_flag = FALSE;
  if (slot_devices[iminor(inode)] == NULL) {
    if (!(slot_devices[iminor(inode)] = kmalloc(sizeof(struct slot_device), GFP_KERNEL))) {
      return -ENOMEM;
    }
    slot_devices[iminor(inode)]->channels = NULL;
  }
  ((struct fd_data*)file->private_data)->slot_dev = slot_devices[iminor(inode)];
  
  printk("Invoking device_open(%p)\n", file);
  return SUCCESS;
}

//---------------------------------------------------------------
static int device_release( struct inode* inode, struct file* file) {
  kfree(file->private_data);
  return SUCCESS;
}

//---------------------------------------------------------------
// a process which has already opened
// the device file attempts to read from it
static ssize_t device_read(struct file* file, char __user* buffer, size_t length, loff_t* offset) {
  ssize_t i;
  struct channel_node* current_channel = ((struct fd_data*)file->private_data)->current_channel;
  // check if a channel has been selected
  if (((struct fd_data*)file->private_data)->current_channel == NULL) {
    printk("Invoking device_read(%p,%ld) - no channel selected\n", file, length);
    return -EINVAL;
  }
  if (buffer == NULL) {
    printk("Invoking device_read(%p,%ld) - message too long\n", file, length);
    return -EINVAL;
  }
  // check if the message exists in the channel
  if (current_channel->has_message == FALSE) {
    printk("Invoking device_read(%p,%ld) - no message in channel\n", file, length);
    return -EWOULDBLOCK;
  }
  if (length < current_channel->message_length) {
    printk("Invoking device_read(%p,%ld) - message too long\n", file, length);
    return -ENOSPC;
  }
  // copy the message from kernel space to user space
  for (i = 0; i < current_channel->message_length; i++) {
    if (put_user(current_channel->message[i], &buffer[i]) < 0) {
      return -EFAULT;
    }
  }
  return current_channel->message_length;
}

//---------------------------------------------------------------
// a processs which has already opened
// the device file attempts to write to it
static ssize_t device_write(struct file* file, const char __user* buffer, size_t length, loff_t* offset) {
  ssize_t i;
  char* temp_message;
  struct channel_node* current_channel = ((struct fd_data*)file->private_data)->current_channel;
  // check if a channel has been selected
  if (((struct fd_data*)file->private_data)->current_channel == NULL) {
    printk("Invoking device_write(%p,%ld) - no channel selected\n", file, length);
    return -EINVAL;
  }
  if (buffer == NULL) {
    printk("Invoking device_write(%p,%ld) - message too long\n", file, length);
    return -EINVAL;
  }
  // check if the message is too long or empty
  if (length > BUF_LEN || length == 0) {
    printk("Invoking device_write(%p,%ld) - message too long\n", file, length);
    return -EMSGSIZE;
  }

  printk("Invoking device_write(%p,%ld)\n", file, length);
  if (!(temp_message = kmalloc(length * sizeof(char), GFP_KERNEL))) {
    return -ENOMEM;
  }
  // copy the message from user space to kernel space
  for (i = 0; i < length; i++) {
    if (get_user(temp_message[i], &buffer[i]) < 0) {
      kfree(temp_message);
      return -EFAULT;
    }
  }
  if (((struct fd_data*)file->private_data)->encryption_flag == TRUE) {
    // apply censorship to the message
    for (i = 3; i < length; i+=4) {
      temp_message[i] = '#';
      }
    }
  kfree(current_channel->message);
  current_channel->message = temp_message;
  current_channel->message_length = length;
  current_channel->has_message = TRUE;
  return length;
}

struct channel_node* create_channel_node(unsigned long channel_id) {
  struct channel_node* new_node;
  if(!(new_node = kmalloc(sizeof(struct channel_node), GFP_KERNEL))) {
      return NULL;
    }
    new_node->channel_id = channel_id;
    new_node->has_message = FALSE;
    new_node->next = NULL;
    new_node->message = NULL;
    new_node->message_length = 0;
    return new_node;
}

struct channel_node* get_channel_node(struct slot_device* slot_dev, unsigned long channel_id) {
  // get the channel node for the given channel id, creating it if it doesn't exist
  struct channel_node* curr = slot_dev->channels;
  struct channel_node* new_channel;
  if (curr == NULL) {
    if ((curr = create_channel_node(channel_id)) == NULL) {
      return NULL;
    }
    slot_dev->channels = curr;
    return curr;
  }

  while (TRUE) {
    if (curr->channel_id == channel_id) {
      return curr;
    }
    if (curr->next == NULL) {
      break;
    }
    curr = curr->next;

  }
  if ((new_channel = create_channel_node(channel_id)) == NULL) {
    return NULL;
  }
  curr->next = new_channel;
  return new_channel;
}


//----------------------------------------------------------------
static long device_ioctl(struct file* file, unsigned int ioctl_command_id, unsigned long ioctl_param) {
  struct channel_node* channel;
  // Switch according to the ioctl called
  switch( ioctl_command_id ) {
    // Set the message of the device driver
    case MSG_SLOT_CHANNEL: {
      if (ioctl_param == 0) {
        printk( "Invoking ioctl: channel id is 0\n" );
        return -EINVAL;
      }
      channel = get_channel_node(((struct fd_data*)file->private_data)->slot_dev, ioctl_param);
      if (channel == NULL) {
        return -ENOMEM;
      }
      ((struct fd_data*)file->private_data)->current_channel = channel;
      printk( "Invoking ioctl: setting channel to %ld\n", ioctl_param );
      break;
    }
    // Set the encryption flag of the device driver
    case MSG_SLOT_SET_CEN: {
      if (ioctl_param != TRUE && ioctl_param != FALSE) {
        printk( "Invoking ioctl: encryption flag is not 0 or 1\n");
        return -EINVAL;
      }
      printk( "Invoking ioctl: setting encryption flag to %ld\n", ioctl_param);
      ((struct fd_data*)file->private_data)->encryption_flag = ioctl_param;
      break;
    }
    default: {
      printk( "Invoking ioctl: unknown command "
              "(%d)\n", ioctl_command_id );
      return -EINVAL;
    }
  }

  return SUCCESS;
}

//==================== DEVICE SETUP =============================

// This structure will hold the functions to be called
// when a process does something to the device we created
struct file_operations Fops = {
  .owner	  = THIS_MODULE, 
  .read           = device_read,
  .write          = device_write,
  .open           = device_open,
  .unlocked_ioctl = device_ioctl,
  .release        = device_release,
};

//---------------------------------------------------------------
// Initialize the module - Register the character device
static int __init simple_init(void) {
  int rc = -1;

  // Register driver capabilities. Obtain major num
  rc = register_chrdev( MAJOR_NUM, DEVICE_RANGE_NAME, &Fops );

  // Negative values signify an error
  if( rc < 0 ) {
    printk( KERN_ERR "%s registraion failed for  %d\n",
                       DEVICE_FILE_NAME, MAJOR_NUM );
    return rc;
  }

  printk( "Registeration is successful. ");
  printk( "If you want to talk to the device driver,\n" );
  printk( "you have to create a device file:\n" );
  printk( "mknod /dev/%s c %d 0\n", DEVICE_FILE_NAME, MAJOR_NUM );
  printk( "You can echo/cat to/from the device file.\n" );
  printk( "Dont forget to rm the device file and "
          "rmmod when you're done\n" );

  return 0;
}

//---------------------------------------------------------------
static void __exit simple_cleanup(void) {
  // Unregister the device
  // Should always succeed
  int i;
  for (i = 0; i < 256; i++) {
    if (slot_devices[i] != NULL) {
      struct channel_node* current_channel = slot_devices[i]->channels;
      while (current_channel != NULL) {
        struct channel_node* next_channel = current_channel->next;
        kfree(current_channel->message);
        kfree(current_channel);
        current_channel = next_channel;
      }
      kfree(slot_devices[i]);
    }
  }

  unregister_chrdev(MAJOR_NUM, DEVICE_RANGE_NAME);
}

//---------------------------------------------------------------
module_init(simple_init);
module_exit(simple_cleanup);

//========================= END OF FILE =========================