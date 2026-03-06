/*
 *
 * CSEE 4840 Lab 2 for 2019
 *
 * Name/UNI: Kambinachi Obioha (kno2117) and Rohit BisWas (rb3908)
 */
#include "fbputchar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "usbkeyboard.h"
#include <pthread.h>

/* Update SERVER_HOST to be the IP address of
 * the chat server you are connecting to
 */
/* arthur.cs.columbia.edu */
#define SERVER_HOST "128.59.19.114"
#define SERVER_PORT 42000

#define BUFFER_SIZE 128

/*
 * References:
 *
 * https://web.archive.org/web/20130307100215/http://beej.us/guide/bgnet/output/html/singlepage/bgnet.html
 *
 * http://www.thegeekstuff.com/2011/12/c-socket-programming/
 *
 */

/* Screen layout constants */
#define NUM_COLS      64
#define RECV_TOP      0
#define RECV_BOTTOM   20   /* rows 0..20 = 21 rows for received/sent messages */
#define DIVIDER_ROW   21
#define INPUT_ROW     22   /* rows 22..23 = 2 rows for input */
#define INPUT_ROWS    2

/* Input buffer */
#define INPUT_BUF_SIZE 128
static char input_buf[INPUT_BUF_SIZE];
static int input_len = 0;
static int cursor_pos = 0;

/* Receive area state */
static int recv_row = 0;

/* Thread synchronization */
static pthread_mutex_t display_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Previous USB keyboard packet for debouncing */
static struct usb_keyboard_packet prev_packet;

int sockfd; /* Socket file descriptor */

struct libusb_device_handle *keyboard;
uint8_t endpoint_address;

pthread_t network_thread;
void *network_thread_f(void *);

/* USB HID keycode to ASCII mapping (unshifted) */
static const char keycode_to_ascii[128] = {
  /* 0x04 - 0x1D: a-z */
  [0x04] = 'a', [0x05] = 'b', [0x06] = 'c', [0x07] = 'd',
  [0x08] = 'e', [0x09] = 'f', [0x0A] = 'g', [0x0B] = 'h',
  [0x0C] = 'i', [0x0D] = 'j', [0x0E] = 'k', [0x0F] = 'l',
  [0x10] = 'm', [0x11] = 'n', [0x12] = 'o', [0x13] = 'p',
  [0x14] = 'q', [0x15] = 'r', [0x16] = 's', [0x17] = 't',
  [0x18] = 'u', [0x19] = 'v', [0x1A] = 'w', [0x1B] = 'x',
  [0x1C] = 'y', [0x1D] = 'z',
  /* 0x1E - 0x27: 1-9, 0 */
  [0x1E] = '1', [0x1F] = '2', [0x20] = '3', [0x21] = '4',
  [0x22] = '5', [0x23] = '6', [0x24] = '7', [0x25] = '8',
  [0x26] = '9', [0x27] = '0',
  /* Special keys */
  [0x2C] = ' ',    /* Space */
  [0x2D] = '-',    /* Minus */
  [0x2E] = '=',    /* Equal */
  [0x2F] = '[',    /* Left bracket */
  [0x30] = ']',    /* Right bracket */
  [0x31] = '\\',   /* Backslash */
  [0x33] = ';',    /* Semicolon */
  [0x34] = '\'',   /* Apostrophe */
  [0x35] = '`',    /* Grave accent */
  [0x36] = ',',    /* Comma */
  [0x37] = '.',    /* Period */
  [0x38] = '/',    /* Slash */
};

/* USB HID keycode to ASCII mapping (shifted) */
static const char keycode_to_ascii_shifted[128] = {
  /* 0x04 - 0x1D: A-Z */
  [0x04] = 'A', [0x05] = 'B', [0x06] = 'C', [0x07] = 'D',
  [0x08] = 'E', [0x09] = 'F', [0x0A] = 'G', [0x0B] = 'H',
  [0x0C] = 'I', [0x0D] = 'J', [0x0E] = 'K', [0x0F] = 'L',
  [0x10] = 'M', [0x11] = 'N', [0x12] = 'O', [0x13] = 'P',
  [0x14] = 'Q', [0x15] = 'R', [0x16] = 'S', [0x17] = 'T',
  [0x18] = 'U', [0x19] = 'V', [0x1A] = 'W', [0x1B] = 'X',
  [0x1C] = 'Y', [0x1D] = 'Z',
  /* 0x1E - 0x27: ! @ # $ % ^ & * ( ) */
  [0x1E] = '!', [0x1F] = '@', [0x20] = '#', [0x21] = '$',
  [0x22] = '%', [0x23] = '^', [0x24] = '&', [0x25] = '*',
  [0x26] = '(', [0x27] = ')',
  /* Special keys shifted */
  [0x2C] = ' ',    /* Space */
  [0x2D] = '_',    /* Underscore */
  [0x2E] = '+',    /* Plus */
  [0x2F] = '{',    /* Left brace */
  [0x30] = '}',    /* Right brace */
  [0x31] = '|',    /* Pipe */
  [0x33] = ':',    /* Colon */
  [0x34] = '"',    /* Double quote */
  [0x35] = '~',    /* Tilde */
  [0x36] = '<',    /* Less than */
  [0x37] = '>',    /* Greater than */
  [0x38] = '?',    /* Question mark */
};

/* Display a message in the receive area with character wrapping.
 * Must be called with display_mutex held. */
static void display_message(const char *msg)
{
  int col = 0;
  int ended_with_newline = 0;

  while (*msg) {
    if (*msg == '\n') {
      recv_row++;
      col = 0;
      ended_with_newline = 1;
      if (recv_row > RECV_BOTTOM) {
        fbscrollup(RECV_TOP, RECV_BOTTOM);
        recv_row = RECV_BOTTOM;
      }
      fbclearrow(recv_row);
      msg++;
      continue;
    }

    if (col >= NUM_COLS) {
      recv_row++;
      col = 0;
      if (recv_row > RECV_BOTTOM) {
        fbscrollup(RECV_TOP, RECV_BOTTOM);
        recv_row = RECV_BOTTOM;
      }
      fbclearrow(recv_row);
    }

    fbputchar(*msg, recv_row, col);
    col++;
    ended_with_newline = 0;
    msg++;
  }

  /* If message did not already end with newline, advance to next row. */
  if (!ended_with_newline) {
    recv_row++;
    if (recv_row > RECV_BOTTOM) {
      fbscrollup(RECV_TOP, RECV_BOTTOM);
      recv_row = RECV_BOTTOM;
    }
    fbclearrow(recv_row);
  }
}

/* Redraw the input area (rows 22-23) with buffer contents and cursor.
 * Must be called with display_mutex held. */
static void redraw_input(void)
{
  int i, row, col;

  /* Clear both input rows */
  fbclearrow(INPUT_ROW);
  fbclearrow(INPUT_ROW + 1);

  /* Draw buffer contents */
  for (i = 0; i < input_len; i++) {
    row = INPUT_ROW + (i / NUM_COLS);
    col = i % NUM_COLS;
    if (row < INPUT_ROW + INPUT_ROWS)
      fbputchar(input_buf[i], row, col);
  }

  /* Draw cursor as underscore */
  row = INPUT_ROW + (cursor_pos / NUM_COLS);
  col = cursor_pos % NUM_COLS;
  if (row < INPUT_ROW + INPUT_ROWS)
    fbputchar('_', row, col);
}

/* Insert a character at the cursor position */
static void handle_key(char c)
{
  int max_input = INPUT_ROWS * NUM_COLS; /* max chars that fit on screen */
  if (input_len >= INPUT_BUF_SIZE - 1 || input_len >= max_input)
    return;

  /* Shift characters right to make room */
  memmove(&input_buf[cursor_pos + 1], &input_buf[cursor_pos],
          input_len - cursor_pos);
  input_buf[cursor_pos] = c;
  input_len++;
  cursor_pos++;
}

/* Delete the character before the cursor */
static void handle_backspace(void)
{
  if (cursor_pos > 0) {
    memmove(&input_buf[cursor_pos - 1], &input_buf[cursor_pos],
            input_len - cursor_pos);
    input_len--;
    cursor_pos--;
  }
}

/* Send the current input buffer and display it in the receive area.
 * Must be called with display_mutex held. */
static void handle_enter(void)
{
  char sendbuf[INPUT_BUF_SIZE + 2];

  if (input_len == 0)
    return;

  input_buf[input_len] = '\0';

  /* Send to server with newline */
  snprintf(sendbuf, sizeof(sendbuf), "%s\n", input_buf);
  write(sockfd, sendbuf, strlen(sendbuf));

  /* Clear input buffer and redraw */
  input_len = 0;
  cursor_pos = 0;
  redraw_input();
}

/* Check if a keycode appears in a packet's keycode array */
static int is_key_in_packet(uint8_t keycode, const struct usb_keyboard_packet *pkt)
{
  int i;
  if (keycode == 0) return 0;
  for (i = 0; i < 6; i++) {
    if (pkt->keycode[i] == keycode)
      return 1;
  }
  return 0;
}

/* Process a USB keyboard packet, handling newly pressed keys */
static void process_packet(const struct usb_keyboard_packet *pkt)
{
  int i;
  int shift = (pkt->modifiers & (USB_LSHIFT | USB_RSHIFT)) ? 1 : 0;

  for (i = 0; i < 6; i++) {
    uint8_t keycode = pkt->keycode[i];
    if (keycode == 0) continue;

    /* Only process newly pressed keys */
    if (is_key_in_packet(keycode, &prev_packet))
      continue;

    /* ESC: exit program */
    if (keycode == 0x29) {
      pthread_cancel(network_thread);
      pthread_join(network_thread, NULL);
      exit(0);
    }

    pthread_mutex_lock(&display_mutex);

    if (keycode == 0x28) {
      /* Enter */
      handle_enter();
    } else if (keycode == 0x2A) {
      /* Backspace */
      handle_backspace();
      redraw_input();
    } else if (keycode == 0x50) {
      /* Left Arrow */
      if (cursor_pos > 0) cursor_pos--;
      redraw_input();
    } else if (keycode == 0x4F) {
      /* Right Arrow */
      if (cursor_pos < input_len) cursor_pos++;
      redraw_input();
    } else {
      /* Regular character key */
      if (keycode < 128) {
        char c = shift ? keycode_to_ascii_shifted[keycode]
                       : keycode_to_ascii[keycode];
        if (c != 0) {
          handle_key(c);
          redraw_input();
        }
      }
    }

    pthread_mutex_unlock(&display_mutex);
  }
}

int main()
{
  int err;

  struct sockaddr_in serv_addr;

  struct usb_keyboard_packet packet;
  int transferred;

  if ((err = fbopen()) != 0) {
    fprintf(stderr, "Error: Could not open framebuffer: %d\n", err);
    exit(1);
  }

  /* Clear screen and draw initial layout */
  fbclearscreen();
  fbdrawline(DIVIDER_ROW);

  /* Initialize previous packet */
  memset(&prev_packet, 0, sizeof(prev_packet));

  /* Draw initial cursor */
  pthread_mutex_lock(&display_mutex);
  redraw_input();
  pthread_mutex_unlock(&display_mutex);

  /* Open the keyboard */
  if ( (keyboard = openkeyboard(&endpoint_address)) == NULL ) {
    fprintf(stderr, "Did not find a keyboard\n");
    exit(1);
  }

  /* Create a TCP communications socket */
  if ( (sockfd = socket(AF_INET, SOCK_STREAM, 0)) < 0 ) {
    fprintf(stderr, "Error: Could not create socket\n");
    exit(1);
  }

  /* Get the server address */
  memset(&serv_addr, 0, sizeof(serv_addr));
  serv_addr.sin_family = AF_INET;
  serv_addr.sin_port = htons(SERVER_PORT);
  if ( inet_pton(AF_INET, SERVER_HOST, &serv_addr.sin_addr) <= 0) {
    fprintf(stderr, "Error: Could not convert host IP \"%s\"\n", SERVER_HOST);
    exit(1);
  }

  /* Connect the socket to the server */
  if ( connect(sockfd, (struct sockaddr *) &serv_addr, sizeof(serv_addr)) < 0) {
    fprintf(stderr, "Error: connect() failed.  Is the server running?\n");
    exit(1);
  }

  /* Start the network thread */
  pthread_create(&network_thread, NULL, network_thread_f, NULL);

  /* Look for and handle keypresses */
  for (;;) {
    libusb_interrupt_transfer(keyboard, endpoint_address,
			      (unsigned char *) &packet, sizeof(packet),
			      &transferred, 0);
    if (transferred == sizeof(packet)) {
      process_packet(&packet);
      memcpy(&prev_packet, &packet, sizeof(packet));
    }
  }

  /* Terminate the network thread */
  pthread_cancel(network_thread);

  /* Wait for the network thread to finish */
  pthread_join(network_thread, NULL);

  return 0;
}

void *network_thread_f(void *ignored)
{
  char recvBuf[BUFFER_SIZE];
  int n;
  /* Receive data */
  while ( (n = read(sockfd, &recvBuf, BUFFER_SIZE - 1)) > 0 ) {
    recvBuf[n] = '\0';

    pthread_mutex_lock(&display_mutex);
    display_message(recvBuf);
    pthread_mutex_unlock(&display_mutex);
  }

  return NULL;
}
