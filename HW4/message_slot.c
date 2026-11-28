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

MODULE_LICENSE("GPL");

//Our custom definitions of IOCTL operations
#include "message_slot.h"


//Do we need to encrypt?
static int encryption_flag = 0;

struct channel_node {
  unsigned long channel_id;
  int has_message;
  unsigned int message_length;
  char* message;
  struct channel_node* next;
};

struct slot_device {
  unsigned int minor;
  struct channel_node* channels;
  struct channel_node* current_channel;
  struct slot_device* next;
};

//================== DEVICE FUNCTIONS ===========================
static int device_open( struct inode* inode,
                        struct file*  file )
{
  if(!(file->private_data = kmalloc(sizeof(struct slot_device), GFP_KERNEL))) {
    return -ENOMEM;
  }
  ((struct slot_device*)file->private_data)->minor = iminor(inode);
  ((struct slot_device*)file->private_data)->channels = NULL;
  ((struct slot_device*)file->private_data)->next = NULL;
  printk("Invoking device_open(%p)\n", file);
  return SUCCESS;
}

//---------------------------------------------------------------
static int device_release( struct inode* inode, struct file* file) {
  struct slot_device* slot_device = ((struct slot_device*)file->private_data);
  struct channel_node* current_channel = slot_device->channels;

  // Free the memory allocated for each channel
  while (current_channel != NULL) {
    struct channel_node* next_channel = current_channel->next;
    kfree(current_channel->message);
    kfree(current_channel);
    current_channel = next_channel;
  }

  // Free the memory allocated for the slot device
  kfree(slot_device);

  return SUCCESS;
}

//---------------------------------------------------------------
// a process which has already opened
// the device file attempts to read from it
static ssize_t device_read(struct file* file, char __user* buffer, size_t length, loff_t* offset) {
  ssize_t i;
  struct channel_node* current_channel = ((struct slot_device*)file->private_data)->current_channel;
  // check if a channel has been selected
  if (((struct slot_device*)file->private_data)->current_channel == NULL) {
    printk("Invoking device_read(%p,%ld) - no channel selected\n", file, length);
    errno = EINVAL;
    return -1;
  }
  // check if the message exists in the channel
  if (current_channel->has_message == FALSE) {
    printk("Invoking device_read(%p,%ld) - no message in channel\n", file, length);
    errno = EWOULDBLOCK;
    return -1;
  }
  // copy the message from kernel space to user space
  for (i = 0; i < current_channel->message_length; i++) {
    if (put_user(encryption_flag && i % 4 == 3 ? '#' : current_channel->message[i], &buffer[i]) == -1) {
      errno = EFAULT;
      return -1;
    }
  }
  return current_channel->message_length;
}

//---------------------------------------------------------------
// a processs which has already opened
// the device file attempts to write to it
static ssize_t device_write(struct file* file, const char __user* buffer, size_t length, loff_t* offset) {
  ssize_t i;
  struct channel_node* current_channel = ((struct slot_device*)file->private_data)->current_channel;
  // check if a channel has been selected
  if (((struct slot_device*)file->private_data)->current_channel == NULL) {
    printk("Invoking device_write(%p,%ld) - no channel selected\n", file, length);
    errno = EINVAL;
    return -1;
  }
  // check if the message is too long or empty
  if (length > BUF_LEN || length == 0 || buffer == NULL) {
    printk("Invoking device_write(%p,%ld) - message too long\n", file, length);
    errno = EMSGSIZE;
    return -1;
  }

  printk("Invoking device_write(%p,%ld)\n", file, length);
  if((current_channel->message == NULL) == -1) {
    errno = ENOMEM;
    return -1;
  }
  // copy the message from user space to kernel space
  for (i = 0; i < length; i++) {
    if (get_user(current_channel->message[i], (encryption_flag && (i % 4 == 3)) ? '#' : &buffer[i]) == -1) {
      errno = EFAULT;
      return -1;
    }
  }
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
    return new_node;
}

struct channel_node* get_channel_node(unsigned long channel_id) {
  // get the channel node for the given channel id, creating it if it doesn't exist
  struct channel_node* current = slot_dev->channels;
  struct channel_node* new_channel;
  if (current == NULL) {
    if ((current = create_channel_node(channel_id)) == NULL) {
      return NULL;
    }
    slot_dev->channels = current;
  }

  while (current->next != NULL) {
    if (current->channel_id == channel_id) {
      return current;
    }
    current = current->next;
  }
  if ((new_channel = create_channel_node(channel_id)) == NULL) {
    return NULL;
  }
  current->next = new_channel;
  return new_channel;
}


//----------------------------------------------------------------
static long device_ioctl(struct file* file, unsigned int ioctl_command_id, unsigned long ioctl_param) {
  // Switch according to the ioctl called
  switch( ioctl_command_id ) {
    // Set the message of the device driver
    case MSG_SLOT_CHANNEL:
    if (ioctl_param == 0) {
      printk( "Invoking ioctl: channel id is 0\n" );
      errno = EINVAL;
      return -1;
    }
    struct channel_node* channel = get_channel_node(ioctl_param);
      if (channel == NULL) {
        //TODO: handle error
        return -1;
      }
      ((struct slot_device*)file->private_data)->current_channel = channel;
      printk( "Invoking ioctl: setting channel to %ld\n", ioctl_param );
      break;

    // Set the encryption flag of the device driver
    case MSG_SLOT_SET_CEN:
      printk( "Invoking ioctl: setting encryption flag to %ld\n", ioctl_param);
      encryption_flag = ioctl_param;
      break;

    default:
      printk( "Invoking ioctl: unknown command "
              "(%d)\n", ioctl_command_id );
      errno = EINVAL;
      return -1;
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
static int __init simple_init(void)
{
  int rc = -1;

  // Register driver capabilities. Obtain major num
  rc = register_chrdev( MAJOR_NUM, DEVICE_RANGE_NAME, &Fops );

  // Negative values signify an error
  if( rc < 0 ) {
    printk( KERN_ALERT "%s registraion failed for  %d\n",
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
static void __exit simple_cleanup(void)
{
  // Unregister the device
  // Should always succeed
  unregister_chrdev(MAJOR_NUM, DEVICE_RANGE_NAME);
}

//---------------------------------------------------------------
module_init(simple_init);
module_exit(simple_cleanup);

//========================= END OF FILE =========================