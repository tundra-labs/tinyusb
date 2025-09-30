/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "bsp/board_api.h"
#include "tusb.h"

/* This MIDI example send sequence of note (on/off) repeatedly. To test on PC, you need to install
 * synth software and midi connection management software. On
 * - Linux (Ubuntu): install qsynth, qjackctl. Then connect TinyUSB output port to FLUID Synth input port
 * - Windows: install MIDI-OX
 * - MacOS: SimpleSynth
 */

//--------------------------------------------------------------------+
// MACRO CONSTANT TYPEDEF PROTYPES
//--------------------------------------------------------------------+

/* Blink pattern
 * - 250 ms  : device not mounted
 * - 1000 ms : device mounted
 * - 2500 ms : device is suspended
 */
enum  {
  BLINK_NOT_MOUNTED = 250,
  BLINK_MOUNTED = 1000,
  BLINK_SUSPENDED = 2500,
};

static uint32_t blink_interval_ms = BLINK_NOT_MOUNTED;

void led_blinking_task(void);
void midi_task(void);

/*------------- MAIN -------------*/
int main(void) {
  board_init();

  // init device stack on configured roothub port
  tusb_rhport_init_t dev_init = {
    .role = TUSB_ROLE_DEVICE,
    .speed = TUSB_SPEED_AUTO
  };
  tusb_init(BOARD_TUD_RHPORT, &dev_init);

  if (board_init_after_tusb) {
    board_init_after_tusb();
  }

  while (1) {
    tud_task(); // tinyusb device task
    //led_blinking_task();
    midi_task();
  }
}

//--------------------------------------------------------------------+
// Device callbacks
//--------------------------------------------------------------------+

// Invoked when device is mounted
void tud_mount_cb(void) {
  blink_interval_ms = BLINK_MOUNTED;
}

// Invoked when device is unmounted
void tud_umount_cb(void) {
  blink_interval_ms = BLINK_NOT_MOUNTED;
}

// Invoked when usb bus is suspended
// remote_wakeup_en : if host allow us  to perform remote wakeup
// Within 7ms, device must draw an average of current less than 2.5 mA from bus
void tud_suspend_cb(bool remote_wakeup_en) {
  (void) remote_wakeup_en;
  blink_interval_ms = BLINK_SUSPENDED;
}

// Invoked when usb bus is resumed
void tud_resume_cb(void) {
  blink_interval_ms = tud_mounted() ? BLINK_MOUNTED : BLINK_NOT_MOUNTED;
}

//--------------------------------------------------------------------+
// MIDI Task
//--------------------------------------------------------------------+

// Variable that holds the current position in the sequence.
uint32_t note_pos = 0;

// Store example melody as an array of note values
const uint8_t note_sequence[] = {
  74,78,81,86,90,93,98,102,57,61,66,69,73,78,81,85,88,92,97,100,97,92,88,85,81,78,
  74,69,66,62,57,62,66,69,74,78,81,86,90,93,97,102,97,93,90,85,81,78,73,68,64,61,
  56,61,64,68,74,78,81,86,90,93,98,102
};

#define MIDI_BUF_SIZE 64
__attribute__((aligned(4))) uint8_t midi_rx_buffer[MIDI_BUF_SIZE];
__attribute__((aligned(4))) uint8_t midi_rx_payload[MIDI_BUF_SIZE];
__attribute__((aligned(4))) uint8_t midi_tx_buffer[MIDI_BUF_SIZE];
uint8_t rx_index = 0;
uint8_t rx_complete = 0;
volatile uint8_t tx_head = 0;         // Send queue head (next to send)
volatile uint8_t tx_tail = 0;         // Send queue tail (where to add)
volatile uint8_t tx_busy = 0; // EP3 IN busy flag

typedef enum {
  //bootloader only
  CMD_SB_WRITE_CHUNK, // secure bootloader
  CMD_SB_COMMIT_PAGE,
  CMD_SB_VERIFY, // use crc or hash to verify, verify N bytes starting from programm address
  CMD_BOOTLOAD_END,
  // common commands:
  CMD_RESERVED0, // commit scratchpad to flash
  CMD_RESERVED1,
  CMD_LOAD_CAL_SCRATCHPAD, // load flash memory into ram calibration scratch pad
  CMD_COMMIT_CAL_SCRATCHPAD, // commit scratchpad to flash
  CMD_WW_SERIAL, // unique device serial number
  CMD_CHIP_UUID, // ch32x035 chip uuid
  CMD_HWID, // werewolf product code
  CMD_FWID, // major.minor.patch
  CMD_MFG_DATE, // DDMMMYYYY
  CMD_FLASH_LED_SEQUENCE_ADVANCED, // write only, read returns confirm sequence received (todo: alternate return when sequence done)
  CMD_FLASH_LED, // write only, returns confirm sequence received
  CMD_LED_DISABLE,
  CMD_ENCRYPT_MSG,
  CMD_PDO_LOG,
  CMD_VOLTAGE,
  CMD_CURRENT_LIMIT, // optional current limit for pd negotiation
  CMD_JUMP_TO_BOOTLOAD,

  N_WEREWOLF_WEBUSB_COMMANDS
} WEREWOLF_WEBUSB_COMMANDS_T;

bool process_vflex_command(uint8_t * buffer_ptr, uint8_t buffer_len, uint8_t * return_buffer_ptr, uint8_t * return_buffer_len){
  printf("%d\r\n", buffer_len);
  uint8_t command_code = buffer_ptr[1];
  //char val = buffer_ptr[2];
  bool write_n_read = command_code & 0x80;
  //bool scratch_n_flash = (command_code & 0x40); 
  //bool flash_n_scratch = !scratch_n_flash; // if set true then write to flash directly, otherwise to scratchpad
  command_code = command_code & 0x3F;
  return_buffer_ptr[1] = command_code;
  *return_buffer_len = 2;

    //if(flash_n_scratch) { load_flash_to_struct(&cal_data_scratchpad); }

    //uint8_t bootloader_preamble_len = 4;
    //uint8_t bootloader_usb_packet_size= 64;
    //uint8_t bootloader_max_data_len = bootloader_usb_packet_size - bootloader_preamble_len;
    //uint8_t bootloader_packet_len = isp_cmd_t->Len;
    //uint8_t bootloader_data_len = bootloader_packet_len - bootloader_preamble_len;
    //uint8_t s; // bootloader status
    switch(command_code) { // todo: source of truth?
      //#ifdef APP_MODE
      //case CMD_PDO_LOG : 
      //{
      //  //format in : len, cmd,chunk_id 
      //  //format out : len, cmd, chunk_id, data[0+8*chunk_id] .. data[8+*chunk_id]
      //  if (write_n_read) { // erase
      //    printf("clear pdo log\r\n");
      //    FLASH_Unlock_Fast();
      //    FLASH_ErasePage_Fast(PDO_LOG_PARTITION_ADDRESS);
      //    vflex_logger_t log_data = {0};
      //    write_pdo_log_to_flash(&log_data);
      //  } else { // read  one 7 byte chunk
      //    uint8_t preamble_len = 3;
      //    uint8_t payload_size = 8;
      //    uint8_t pdo_access_request = buffer_ptr[2];
      //    vflex_logger_t log_data;
      //    load_pdo_log_from_flash(&log_data);
      //    return_buffer_ptr[0] = *return_buffer_len = preamble_len+payload_size; // len
      //    // untouched return_buffer_ptr[1] // command
      //    uint8_t chunkid = return_buffer_ptr[2] = buffer_ptr[2]; // same subcommand / chunkid
      //    memcpy(&return_buffer_ptr[3], ((uint8_t*)&log_data) + payload_size * chunkid, payload_size); // payload
      //  //} else { //error
      //  //    printf("error pdo access \r\n");
      //  //}
      //  }
      //  break;
      //}
      //case CMD_JUMP_TO_BOOTLOAD:
      //   printf("app end jump to bootloader\r\n");
      //   Delay_Ms(100);
      //   //NVIC_SystemReset();
      //   WWDG_Config(0x75, 0x5f, WWDG_Prescaler_8);
      //   WWDG_Feed();

      //   break;
      //case CMD_LED_DISABLE: {
      //  uint8_t preamble_len = 2;
      //  NVIC_DisableIRQ( USBFS_IRQn );
      //  NVIC_DisableIRQ( USBFS_IRQn );

      //  led_disable_during_operation = buffer_ptr[2]; // 1 = disable
      //  if(write_n_read){
      //    cal_data_scratchpad.CAL_DISABLE_LED_DURING_OPERATION = led_disable_during_operation;
      //    write_struct_to_flash(&cal_data_scratchpad);
      //  }
      //  load_flash_to_struct(&cal_data_scratchpad);

      //  return_buffer_ptr[0] = *return_buffer_len = preamble_len + 1;
      //  return_buffer_ptr[2] = cal_data_scratchpad.CAL_DISABLE_LED_DURING_OPERATION;
      //  NVIC_EnableIRQ( USBFS_IRQn );
      //  break;
      //}
      //#endif

      //#ifdef BOOT_MODE
      //case CMD_SB_WRITE_CHUNK: {
      //  uint16_t pg_id = (buffer_ptr[2] << 8) + buffer_ptr[3];
      //  page_id = pg_id;
      //  uint8_t chunk_id = buffer_ptr[4];
      //  //printf("write page:%d/chunk %d! sb\r\n", pg_id, chunk_id);

      //  uint8_t * pub_key = (uint8_t*)(AUTH_KEY_PARTITION_ADDRESS);
      //  uint8_t * encrypted_msg = (buffer_ptr+5);
      //  uint8_t * nonce = (buffer_ptr+5+BOOTLOADER_CHUNK_SIZE);
      //  uint8_t decrypted_msg[BOOTLOADER_CHUNK_SIZE]; // Encrypted message           
      //  crypto_chacha20_djb(decrypted_msg, encrypted_msg, BOOTLOADER_CHUNK_SIZE, pub_key, nonce, 0);

      //  for (uint8_t i = 0; i < BOOTLOADER_CHUNK_SIZE; i++) {
      //    Fast_Program_Buf[(chunk_id*BOOTLOADER_CHUNK_SIZE) + i] = decrypted_msg[i];
      //  }
      //  return_buffer_ptr[0] = *return_buffer_len = 3;
      //  break;
      //}
      //case CMD_SB_COMMIT_PAGE: {
      //   FLASH_Unlock_Fast();
      //   FLASH_ErasePage_Fast(FLASH_Base + 256*page_id );
      //   CH32_IAP_Program(FLASH_Base + 256*page_id , (u32*) Fast_Program_Buf);
      //   return_buffer_ptr[0] = *return_buffer_len = 2;
      //  break;
      //}
      //case CMD_SB_VERIFY: { // todo: use monocypher to compute a hash?
      //  // compute app checksum, store it, and send it back to server for verification
      //  uint16_t sz = (buffer_ptr[2]<<8) + buffer_ptr[3];
      //  load_flash_to_struct(&cal_data_scratchpad);
      //  uint32_t app_size = PDO_LOG_PARTITION_ADDRESS - APP_PARTITION_ADDRESS;
      //  uint8_t app_checksum = crc(0, 0x5000, app_size);
      //  cal_data_scratchpad.CRC = app_checksum;
      //  write_struct_to_flash(&cal_data_scratchpad);

      //  return_buffer_ptr[0] = *return_buffer_len = 3;
      //  return_buffer_ptr[2] = app_checksum;
      //  break;
      //}

      //case CMD_BOOTLOAD_END: {
      //   //printf("bootload end\r\n");
      //   verify_start_flag = 0;
      //   bootloader_end_flag = 1;
      //   Program_addr = FLASH_Base;
      //   verify_addr = FLASH_Base;
      //   CodeLen = 0;
      //   FLASH->CTLR |= ((uint32_t)0x00008000);  //FLASH_Lock_Fast
      //   FLASH->CTLR |= ((uint32_t)0x00000080);  //FLASH_Lock
      //   s = ERR_End;

      //  break;
      //                       }
      //#endif // endif
      //case CMD_ENCRYPT_MSG: {
      //    //printf("encrypt\r\n");
      //    uint8_t preamble_len = 2;
      //    uint8_t incoming_packet_len = buffer_ptr[0];
      //    uint8_t incoming_msg_len = incoming_packet_len - preamble_len; 
      //    size_t pub_key_size = 32;
      //    uint8_t * pub_key = (uint8_t*)(AUTH_KEY_PARTITION_ADDRESS);
      //    size_t nonce_size = 8;
      //    uint8_t nonce[] = {0,0,0,0,0,0,0,0};

      //    uint8_t * plain_text = (buffer_ptr+preamble_len);
      //    //uint8_t plain_text [10] = {1}; // Secret message       
      //    uint8_t cipher_text[64]; // Encrypted message           
      //    crypto_chacha20_djb(cipher_text, plain_text, incoming_msg_len, pub_key, nonce, 0);
      //    //for (uint8_t i = 0; i< incoming_msg_len; i++) {
      //    //  printf("%d,",cipher_text[i]);
      //    //} printf("\r\n");

      //    //crypto_chacha20_x(plain_text, cipher_text, 10, pub_key, nonce, 0);

      //    //uint8_t decrypted_text[64]; 
      //    //printf("rx:\r\n");
      //    //for (uint8_t i = 0; i< incoming_msg_len; i++) {
      //    //  printf("%d,",msg_ptr[i]);
      //    //} printf("\r\n");


      //    //crypto_chacha20_djb(decrypted_text, msg_ptr, incoming_msg_len, pub_key, nonce, 0);
      //    //printf("\r\ndecryption:\r\n");
      //    for (uint8_t i = 0; i< incoming_msg_len; i++) {
      //      //printf("%c",cipher_text[i]);
      //      return_buffer_ptr[preamble_len+i] = cipher_text[i];
      //    }
      //    //printf("\r\n");

      //    return_buffer_ptr[0] = *return_buffer_len = preamble_len + incoming_msg_len;
 
      //  break;
      //}
      //case CMD_LOAD_CAL_SCRATCHPAD : {
      //  load_flash_to_struct(&cal_data_scratchpad);
      //  return_buffer_ptr[0] = *return_buffer_len = 2;
      //  //return_buffer_ptr[1] = OK;
      //  cal_flash_print();
      //}
      //  break;
      //case CMD_COMMIT_CAL_SCRATCHPAD: {
      //  //printf("commit scratchpad\r\n");
      //  write_struct_to_flash(&cal_data_scratchpad);
      //  return_buffer_ptr[0] = *return_buffer_len = 2;
      //  //return_buffer_ptr[1] = OK;

      //  cal_flash_print();
      //}
      //  break;
      case CMD_VOLTAGE : {
          uint8_t preamble_len = 2;
            uint16_t req_voltage_mv;
          return_buffer_ptr[0] = *return_buffer_len = preamble_len + 2;
          //printf("voltage. rt len = %d\r\n", return_buffer_ptr[0]);
          if(write_n_read) {
            req_voltage_mv = ((uint16_t)buffer_ptr[2])<<8; // set MSB
            //req_voltage_mv |= ((uint16_t)buffer_ptr[3])&0xFF; // set LSB
            //cal_data_scratchpad.CAL_VOLTAGE = (uint32_t)req_voltage_mv;
          } else {
            req_voltage_mv = 5000; // todo
          }
          //if(flash_n_scratch) {
          //  write_struct_to_flash(&cal_data_scratchpad);
          //  load_flash_to_struct(&cal_data_scratchpad);
          //}

          //printf("v = %d" , cal_data_scratchpad.CAL_VOLTAGE);
          //uint8_t payload_len = 2;
          return_buffer_ptr[2] = (uint8_t)((uint16_t)(req_voltage_mv) >> 8);
          return_buffer_ptr[3] = (uint8_t)((uint16_t)(req_voltage_mv)&0xFF);
        }
          break;
      //case CMD_CURRENT_LIMIT : {
      //    uint8_t preamble_len = 2;
      //    return_buffer_ptr[0] = *return_buffer_len = preamble_len + 2;

      //    if(write_n_read) {
      //      uint16_t req_current_ma = ((uint16_t)buffer_ptr[2])<<8; // set MSB
      //      req_current_ma |= ((uint16_t)buffer_ptr[3])&0xFF; // set LSB
      //      cal_data_scratchpad.CAL_CURRENT_LIMIT= (uint32_t)req_current_ma;
      //    }
      //    if(flash_n_scratch) {
      //      write_struct_to_flash(&cal_data_scratchpad);
      //      load_flash_to_struct(&cal_data_scratchpad);
      //    }
      //    
      //    uint8_t payload_len = 2;
      //    load_flash_to_struct(&cal_data_scratchpad);
      //    return_buffer_ptr[2] = (cal_data_scratchpad.CAL_CURRENT_LIMIT >> 8)&&0xFF;
      //    return_buffer_ptr[3] = (cal_data_scratchpad.CAL_CURRENT_LIMIT)&&0xFF;
      //  }
      //    break;
 
      //case CMD_WW_SERIAL: { // serial number UUID
      //  return_buffer_ptr[0] = *return_buffer_len = 2;

      //  //if(write_n_read) {
      //  //  cal_data_scratchpad.CAL_WW_SERIAL0 = ((uint32_t)buffer_ptr[2])<<24 | ((uint32_t)buffer_ptr[3])<<16 | ((uint32_t)buffer_ptr[4])<<8 | ((uint32_t)buffer_ptr[5]&0xFF);
      //  //  cal_data_scratchpad.CAL_WW_SERIAL1 = ((uint32_t)buffer_ptr[6])<<24 | ((uint32_t)buffer_ptr[7])<<16 | ((uint32_t)buffer_ptr[8])<<8 | ((uint32_t)buffer_ptr[9]&0xFF);
      //  //}
      //  //if (flash_n_scratch) {
      //  //  write_struct_to_flash(&cal_data_scratchpad);
      //  //  load_flash_to_struct(&cal_data_scratchpad);
      //  //}
      //  //
      //  uint8_t serial_arr[8] = {0};
      //  get_serial_number(serial_arr);
      //  uint8_t preamble_len = 2;
      //  uint8_t serial_len = 2*sizeof(uint32_t);
      //  return_buffer_ptr[0] = *return_buffer_len = preamble_len + serial_len;
      //  //for (int i =0; i < serial_len; i ++ ){
      //  for (int i =0; i < serial_len; i ++ ){
      //    //return_buffer_ptr[i+preamble_len] = ((uint8_t*)&cal_data_scratchpad.CAL_WW_SERIAL1)[i];
      //    //return_buffer_ptr[i+preamble_len] = ((uint8_t*)&cal_data_scratchpad.CAL_WW_SERIAL1)[serial_len-i-1];
      //    return_buffer_ptr[i+preamble_len] = serial_arr[serial_len-i-1];
      //  }
      //}
      //break;

      //case CMD_CHIP_UUID: { // get UUID
      //  char chip_id_str[16] = {0};
      //  uint8_t preamble_len = 2;

      //  uint8_t chip_id_len = sprintf(chip_id_str,"%8x%8x", ( *( uint32_t * )0x1FFFF7E8 ), ( *( uint32_t * )0x1FFFF7EC ));

      //  return_buffer_ptr[0] = *return_buffer_len = preamble_len + chip_id_len;
      //  for (int i = 0; i < chip_id_len; i ++) { //
      //    return_buffer_ptr[i+preamble_len] = chip_id_str[i];
      //  }
      //}
      //break;

      //case CMD_HWID: { // get stored voltage setting
      //  return_buffer_ptr[0] = *return_buffer_len = 2;

      //  if(write_n_read) {
      //    cal_data_scratchpad.CAL_CMD_HWID0 = ((uint32_t)buffer_ptr[2])<<24 | ((uint32_t)buffer_ptr[3])<<16 | ((uint32_t)buffer_ptr[4])<<8 | ((uint32_t)buffer_ptr[5]&0xFF);
      //    cal_data_scratchpad.CAL_CMD_HWID1 = ((uint32_t)buffer_ptr[6])<<24 | ((uint32_t)buffer_ptr[7])<<16 | ((uint32_t)buffer_ptr[8])<<8 | ((uint32_t)buffer_ptr[9]&0xFF);
      //  }
      //  if(flash_n_scratch){
      //    write_struct_to_flash(&cal_data_scratchpad);
      //    load_flash_to_struct(&cal_data_scratchpad);
      //  }
      //  uint8_t preamble_len = 2;
      //  uint8_t hwid_len = 2*sizeof(uint32_t);
      //  return_buffer_ptr[0] = *return_buffer_len = preamble_len + hwid_len;
      //  //for (int i =0; i < hwid_len; i ++ ){
      //  for (int i =0; i < hwid_len; i ++ ){
      //    //return_buffer_ptr[i+preamble_len] = ((uint8_t*)&cal_data_scratchpad.CAL_WW_SERIAL1)[i];
      //    return_buffer_ptr[i+preamble_len] = ((uint8_t*)&cal_data_scratchpad.CAL_CMD_HWID1)[hwid_len-i-1];
      //  }
      //}
      //break;
      //case CMD_FWID: {
      //  return_buffer_ptr[0] = *return_buffer_len = 2;
      //  uint8_t preamble_len = 2;
      //  uint8_t fwid_len = 12;
      //  return_buffer_ptr[0] = *return_buffer_len = preamble_len + fwid_len;
      //  for (int i =0; i < fwid_len; i ++ ){
      //    return_buffer_ptr[i+preamble_len] = fw_version[i];
      //  }
      //}
      //break;
      //case CMD_MFG_DATE: { // get stored voltage setting
      //  return_buffer_ptr[0] = *return_buffer_len = 2;
      //  if(write_n_read) {
      //    cal_data_scratchpad.CAL_CMD_MFG_DATE0 = ((uint32_t)buffer_ptr[2])<<24 | ((uint32_t)buffer_ptr[3])<<16 | ((uint32_t)buffer_ptr[4])<<8 | ((uint32_t)buffer_ptr[5]&0xFF);
      //    cal_data_scratchpad.CAL_CMD_MFG_DATE1 = ((uint32_t)buffer_ptr[6])<<24 | ((uint32_t)buffer_ptr[7])<<16 | ((uint32_t)buffer_ptr[8])<<8 | ((uint32_t)buffer_ptr[9]&0xFF);
      //  }
      //  if(flash_n_scratch){
      //    write_struct_to_flash(&cal_data_scratchpad);
      //    load_flash_to_struct(&cal_data_scratchpad);
      //  }
      //  uint8_t preamble_len = 2;
      //  uint8_t hwid_len = 2*sizeof(uint32_t);
      //  return_buffer_ptr[0] = *return_buffer_len = preamble_len + hwid_len;
      //  //for (int i =0; i < hwid_len; i ++ ){
      //  for (int i =0; i < hwid_len; i ++ ){
      //    //return_buffer_ptr[i+preamble_len] = ((uint8_t*)&cal_data_scratchpad.CAL_WW_SERIAL1)[i];
      //    return_buffer_ptr[i+preamble_len] = ((uint8_t*)&cal_data_scratchpad.CAL_CMD_MFG_DATE1)[hwid_len-i-1];
      //  }
      //}
      //break;
 
      //case CMD_FLASH_LED_SEQUENCE_ADVANCED: { // set LED sequence
      //  NVIC_DisableIRQ( USBFS_IRQn );
      //  NVIC_DisableIRQ( USBFS_IRQn );
        //led_control_usb_ready = true;
        //led_control_usb.n_cycles = buffer_ptr[2];
        //led_control_usb.sequence_len = buffer_ptr[3];
        //for (int i = 0; i < led_control_usb.sequence_len; i++) {
        //  led_control_usb.sequence[i] = buffer_ptr[4 + 3*i];
        //  led_control_usb.sequence_times_ms[i] = ((uint16_t)(buffer_ptr[4 + 3*i + 1]) << 8) + ((uint16_t)(buffer_ptr[4 + 3*i + 2]));
        //  //printf("add sequence element %d, time ms: %d", led_control_usb.sequence[i], led_control_usb.sequence_times_ms[i]);

        //}
        //led_control_usb.initialized = 0;
        //led_control_usb.sequence_tracker = 0; // for now make this a binary toggle; doing it this way could maybe mean having a longer sequence than on / off easily in the future
        //led_control_usb.cycle_timer_ms = 0; // 
                                            //
      //  NVIC_EnableIRQ( USBFS_IRQn );
      //}
        //break;

      default:
        break;

        //cal_flash_print();
    }
  //printf("return buffer\r\n");
  return_buffer_ptr[0] = *return_buffer_len;

  return true;
}

//void usb_buffer_init(void)
//{
//  tx_head =0;         // Send queue head (next to send)
//  tx_tail = 0;         // Send queue tail (where to add)
//}

void midi_queue_packet(uint8_t header, uint8_t b1, uint8_t b2, uint8_t b3) {
  // Add packet to queue (4 bytes per packet)
  midi_tx_buffer[tx_tail] = header;
  midi_tx_buffer[tx_tail + 1] = b1;
  midi_tx_buffer[tx_tail + 2] = b2;
  midi_tx_buffer[tx_tail + 3] = b3;
  //tx_tail = (tx_tail + 4) % 64; // Wrap around 64-byte buffer
  tx_tail = (tx_tail + 4); // Wrap around 64-byte buffer
}
void midi_queue_payload(uint8_t payload[], uint8_t length) {
  // Response payload: [B0, B1, B2, B3]
  tx_head = 0;
  tx_tail = 0;
  midi_queue_packet(0x08, 0x80, 0, 0); // Clear buffer
  for (uint8_t i = 0; i < length; i++) {
    uint8_t byte = payload[i];
    uint8_t highNibble = (byte >> 4) & 0x0F;
    uint8_t lowNibble = byte & 0x0F;
    midi_queue_packet(0x09, 0x90, highNibble, lowNibble); // Accumulate
  }
  midi_queue_packet(0x0A, 0xA0, 0, 0); // End of payload
}
void midi_unqueue_payload() {
        //uint8_t header = midi_rx_buffer[0];
        uint8_t status = midi_rx_buffer[1];
        uint8_t data1 = midi_rx_buffer[2];
        uint8_t data2 = midi_rx_buffer[3];
        uint8_t return_msg[32] = {0};
        uint8_t return_msg_len = 0;

        if (status == 0x80)
        { // Clear buffer
            rx_index = 0;
            rx_complete = 0;
        }
        else if (status == 0x90 && rx_index < 64)
        { // Accumulate
            uint8_t byte = (data1 << 4) | data2;
            midi_rx_payload[rx_index++] = byte;
        }
        else if (status == 0xA0)
        { // End of payload
            board_led_write(true);
            rx_complete = 1;
            process_vflex_command(midi_rx_payload, rx_index, return_msg, &return_msg_len);
            midi_queue_payload(return_msg, return_msg_len);
            // todo: send midi in chunks here midi_send_irq_kickoff();
        }
}


void midi_task(void)
{
  //static uint32_t start_ms = 0;

  uint8_t const cable_num = 0; // MIDI jack associated with USB endpoint
  //uint8_t const channel   = 0; // 0 for channel 1

  // The MIDI interface always creates input and output port/jack descriptors
  // regardless of these being used or not. Therefore incoming traffic should be read
  // (possibly just discarded) to avoid the sender blocking in IO
  while (tud_midi_available()) {
    //
    //uint8_t packet[4];
    tud_midi_packet_read(midi_rx_buffer);
    midi_unqueue_payload();
  }
  //write 4 bytes at time until 
  //0,4
  do {
    //tx_busy = 0;
    tud_midi_stream_write(cable_num, &midi_tx_buffer[tx_head], 4);
    tx_head += 4;
  } while (tx_head != tx_tail);

  // send note periodically
  //if (board_millis() - start_ms < 286) {
  //  return; // not enough time
  //}
  //start_ms += 286;

  //// Previous positions in the note sequence.
  //int previous = (int) (note_pos - 1);

  // If we currently are at position 0, set the
  // previous position to the last note in the sequence.
  //if (previous < 0) {
  //  previous = sizeof(note_sequence) - 1;
  //}

  // Send Note On for current position at full velocity (127) on channel 1.
  //uint8_t note_on[3] = { 0x90 | channel, note_sequence[note_pos], 127 };
  //tud_midi_stream_write(cable_num, note_on, 3);

  //// Send Note Off for previous note.
  //uint8_t note_off[3] = { 0x80 | channel, note_sequence[previous], 0};
  //tud_midi_stream_write(cable_num, note_off, 3);

  //// Increment position
  //note_pos++;

  //// If we are at the end of the sequence, start over.
  //if (note_pos >= sizeof(note_sequence)) {
  //  note_pos = 0;
  //}
}

//--------------------------------------------------------------------+
// BLINKING TASK
//--------------------------------------------------------------------+
void led_blinking_task(void)
{
  static uint32_t start_ms = 0;
  static bool led_state = false;

  // Blink every interval ms
  if ( board_millis() - start_ms < blink_interval_ms) return; // not enough time
  start_ms += blink_interval_ms;

  board_led_write(led_state);
  led_state = 1 - led_state; // toggle
}
