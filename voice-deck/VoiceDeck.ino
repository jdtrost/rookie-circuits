/*
  Voice Deck  (Grove version: no breadboard, no SD card)
  ------------------------------------------------------
  Board:   Arduino Nano ESP32 on the Arduino Nano Connector Carrier
  Mic:     INMP441 I2S microphone
  Amp:     MAX98357A I2S amp with speaker
  Storage: the board's own built-in memory (no memory card needed)
  Controls: Grove Dual Button (red = RECORD, green = PLAY), Grove SPEED knob,
            record light (LED + resistor)

  WIRING (carrier Grove ports, named by the pins they use)
    A0/A1 port   -> Dual Button   yellow A0 = red button, white A1 = green button
    A2/A3 port   -> SPEED knob    yellow A2
    SCL/SDA port -> mic           yellow A5 = SCK, white A4 = WS, red = VDD, black = GND
    RX/TX port   -> amp           yellow D0 = LRC, white D1 = BCL, red = V, black = G
    Single wires -> D5 = mic SD, D6 = amp DIN, D7 = resistor + LED, GND = mic L/R,
                    GND = short leg of the LED
    Carrier voltage switch must be on 3.3V.

  HOW IT WORKS
    Hold RECORD  -> records your voice into the board's RAM (up to 2 minutes).
    Let go       -> saves it to built-in memory. Wait for the beep!
    Press PLAY   -> plays it back. Press PLAY again to stop early.
    SPEED knob   -> middle = normal, right = faster + higher (chipmunk),
                    left = slower + lower (giant). Works while it plays!

  ARDUINO IDE SETTINGS (important!)
    Tools > Board            > Arduino Nano ESP32
    Tools > Pin Numbering    > By GPIO number (legacy)
    Tools > Partition Scheme > With FAT partition (the default)
    Then open Tools > Serial Monitor at 115200 baud to see messages.
*/

#include <FFat.h>         // saves files in the board's built-in memory
#include <driver/i2s.h>   // moves sound in from the mic and out to the amp
#include <driver/gpio.h>  // used to send the clock signals to a second set of pins
#include <soc/gpio_struct.h>
#include <esp_rom_gpio.h>

// The sound hardware needs the chip's own GPIO numbers, so this sketch
// requires Tools > Pin Numbering > By GPIO number (legacy).
#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
#error "Please set Tools > Pin Numbering > By GPIO number (legacy), then upload again."
#endif

// ---------------- Pins (names match the labels on the board) ----------------
const int PIN_REC_BTN  = A0;   // red button   (Grove yellow wire)
const int PIN_PLAY_BTN = A1;   // green button (Grove white wire)
const int PIN_KNOB     = A2;   // SPEED knob   (Grove yellow wire)
const int PIN_MIC_BCLK = A5;   // mic SCK      (Grove yellow wire)
const int PIN_MIC_WS   = A4;   // mic WS       (Grove white wire)
const int PIN_MIC_DATA = D5;   // mic SD       (gray wire; "serial data", not SD card)
const int PIN_AMP_YEL  = D0;   // amp port, Grove yellow wire (LRC)
const int PIN_AMP_WHT  = D1;   // amp port, Grove white wire  (BCL)
const int PIN_AMP_DATA = D6;   // amp DIN      (yellow jumper)
const int PIN_LED      = D7;   // record light (through the resistor)

// ---------------- Settings you can change ("YOUR TURN") ----------------
const int   SAMPLE_RATE    = 16000;   // measurements per second
const int   MAX_SECONDS    = 120;     // longest recording
const int   MIC_SLOT       = 0;       // if recordings are silent, change to 1
const int   MIC_GAIN_SHIFT = 14;      // smaller = louder recording (try 12..15)
const float VOLUME         = 0.3;     // playback volume, 0.0 to 1.0
const float KNOB_ZONE      = 0.10;    // size of the "normal speed" zone each side of the middle
const bool  KNOB_REVERSED  = false;   // true if turning right makes it slower
const bool  AMP_CLOCKS_SWAPPED = true;  // no startup beep? try false
const char* FILE_NAME      = "/voice.wav";

// ---------------- Internal stuff ----------------
const i2s_port_t I2S_PORT = I2S_NUM_0;
const int FRAMES = 256;               // frames per chunk (one frame = left + right)
const int DMA_BUFFERS = 16;           // how many chunks the sound hardware can queue up
const uint32_t MAX_SAMPLES = (uint32_t)SAMPLE_RATE * MAX_SECONDS;
int32_t ioBuf[FRAMES * 2];            // 32-bit stereo chunk for I2S
int16_t* recording = nullptr;         // your voice goes here (in RAM) while you talk
bool storageOK = false;               // true when the built-in memory and RAM are ready

// ---------------- Buttons with debounce ----------------
struct Button {
  int pin; bool stable; bool last; unsigned long changedAt;
  void begin(int p) { pin = p; pinMode(pin, INPUT_PULLUP); stable = last = digitalRead(pin); changedAt = 0; }
  // returns true once at the moment the button is pressed
  bool pressed() {
    bool now = digitalRead(pin);
    if (now != last) { last = now; changedAt = millis(); }
    if (millis() - changedAt > 25 && now != stable) {
      stable = now;
      if (stable == LOW) return true;     // pull-up: pressed reads LOW
    }
    return false;
  }
  bool isDown() { return digitalRead(pin) == LOW; }
};
Button recBtn, playBtn;

// ---------------- I2S setup: one port, mic in + amp out, shared clocks ----------------
// The mic and amp must share the same clocks but are plugged into different
// Grove ports, so this copies a clock signal from one pin onto another pin.
void copySignal(int fromPin, int toPin) {
  uint32_t signal = GPIO.func_out_sel_cfg[fromPin].func_sel;
  gpio_reset_pin((gpio_num_t)toPin);
  gpio_set_direction((gpio_num_t)toPin, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(toPin, signal, false, false);
}

void setupI2S() {
  i2s_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX);
  cfg.sample_rate = SAMPLE_RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.intr_alloc_flags = 0;
  cfg.dma_buf_count = DMA_BUFFERS;
  cfg.dma_buf_len = FRAMES;
  cfg.use_apll = false;
  cfg.tx_desc_auto_clear = true;      // send silence when we're not playing

  i2s_pin_config_t pins;
  memset(&pins, 0, sizeof(pins));
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_MIC_BCLK;
  pins.ws_io_num = PIN_MIC_WS;
  pins.data_out_num = PIN_AMP_DATA;
  pins.data_in_num = PIN_MIC_DATA;

  esp_err_t err = i2s_driver_install(I2S_PORT, &cfg, 0, NULL);
  if (err == ESP_OK) err = i2s_set_pin(I2S_PORT, &pins);
  if (err != ESP_OK) Serial.printf("I2S setup error %d\n", err);
  copySignal(PIN_MIC_BCLK, AMP_CLOCKS_SWAPPED ? PIN_AMP_WHT : PIN_AMP_YEL);
  copySignal(PIN_MIC_WS,   AMP_CLOCKS_SWAPPED ? PIN_AMP_YEL : PIN_AMP_WHT);
  i2s_zero_dma_buffer(I2S_PORT);
}

// ---------------- WAV file header (44 bytes) ----------------
void writeWavHeader(File &f, uint32_t dataBytes) {
  uint32_t byteRate = SAMPLE_RATE * 2;
  uint8_t h[44] = {
    'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ',
    16,0,0,0, 1,0, 1,0,               // PCM, mono
    0,0,0,0, 0,0,0,0, 2,0, 16,0,      // sample rate, byte rate, block align, 16-bit
    'd','a','t','a', 0,0,0,0 };
  uint32_t riff = dataBytes + 36;
  memcpy(h + 4, &riff, 4);
  uint32_t sr = SAMPLE_RATE; memcpy(h + 24, &sr, 4);
  memcpy(h + 28, &byteRate, 4);
  memcpy(h + 40, &dataBytes, 4);
  f.write(h, 44);
}

// ---------------- Little sounds so you know it's alive ----------------
void beep(int freq, int ms) {
  int total = SAMPLE_RATE * ms / 1000;
  float phase = 0, step = 2 * PI * freq / SAMPLE_RATE;
  while (total > 0) {
    int n = min(total, FRAMES);
    for (int i = 0; i < n; i++) {
      int32_t s = (int32_t)(sinf(phase) * 0.25f * 2147483647.0f);
      ioBuf[2 * i] = s; ioBuf[2 * i + 1] = s;
      phase += step;
    }
    size_t w; i2s_write(I2S_PORT, ioBuf, n * 8, &w, portMAX_DELAY);
    total -= n;
  }
}

// ---------------- Save the recording from RAM to built-in memory ----------------
// We do this AFTER recording, because writing to built-in memory briefly
// freezes the chip, which would leave tiny gaps in your voice.
bool saveRecording(uint32_t samples) {
  FFat.remove(FILE_NAME);
  File f = FFat.open(FILE_NAME, FILE_WRITE);
  if (!f) { Serial.println("Couldn't open the file to save."); return false; }

  uint32_t dataBytes = samples * 2, done = 0;
  writeWavHeader(f, dataBytes);
  while (done < dataBytes) {
    uint32_t chunk = min((uint32_t)4096, dataBytes - done);
    size_t n = f.write((uint8_t*)recording + done, chunk);
    if (n == 0) break;
    done += n;
  }
  f.close();
  if (done < dataBytes) { Serial.println("Save failed: is the built-in memory full?"); return false; }
  return true;
}

// ---------------- Record while RECORD is held ----------------
void record() {
  Serial.println("Recording... (let go of RECORD to stop)");
  digitalWrite(PIN_LED, HIGH);

  // throw away old sound sitting in the buffers
  size_t got;
  for (int i = 0; i < DMA_BUFFERS; i++) i2s_read(I2S_PORT, ioBuf, sizeof(ioBuf), &got, 50);

  uint32_t count = 0;                             // samples recorded so far
  float prevIn = 0, prevOut = 0;                  // for removing the DC offset
  int peak = 0; unsigned long lastReport = millis();

  while (recBtn.isDown() && count + FRAMES <= MAX_SAMPLES) {
    i2s_read(I2S_PORT, ioBuf, sizeof(ioBuf), &got, portMAX_DELAY);
    int frames = got / 8;
    for (int i = 0; i < frames; i++) {
      float x = (float)(ioBuf[2 * i + MIC_SLOT] >> MIC_GAIN_SHIFT);
      float y = x - prevIn + 0.995f * prevOut;    // simple high-pass filter
      prevIn = x; prevOut = y;
      int s = (int)y;
      if (s > 32767) s = 32767;
      if (s < -32768) s = -32768;
      recording[count++] = (int16_t)s;
      if (abs(s) > peak) peak = abs(s);
    }
    if (millis() - lastReport > 500) {            // show the mic level
      Serial.printf("  level %5d  %s\n", peak, peak > 30000 ? "(too loud: raise MIC_GAIN_SHIFT)" : "");
      peak = 0; lastReport = millis();
    }
  }
  digitalWrite(PIN_LED, LOW);

  Serial.println("Saving... (wait for the beep)");
  if (saveRecording(count)) {
    Serial.printf("Saved %.1f seconds to %s\n", (float)count / SAMPLE_RATE, FILE_NAME);
    beep(1320, 80);                               // high beep = saved
  } else {
    beep(220, 400);                               // long low beep = problem
  }
}

// ---------------- Play back, with the SPEED knob ----------------
float readSpeed() {
  float k = analogRead(PIN_KNOB) / 4095.0f;        // 0.0 .. 1.0
  if (KNOB_REVERSED) k = 1.0f - k;
  if (fabsf(k - 0.5f) < KNOB_ZONE) k = 0.5f;       // a "normal speed" zone in the middle
  return powf(2.0f, (k - 0.5f) * 2.0f);            // 0.5x .. 1x .. 2x
}

void play() {
  File f = FFat.open(FILE_NAME, FILE_READ);
  if (!f || f.size() <= 44) { Serial.println("Nothing recorded yet. Hold RECORD first!"); if (f) f.close(); return; }

  uint32_t total = (f.size() - 44) / 2;            // number of samples in the file
  if (total < 2) { f.close(); Serial.println("Recording too short."); return; }
  const int BLK = 1024;
  static int16_t blk[BLK];
  uint32_t blkStart = 0; int blkLen = 0;
  double pos = 0;
  float speed = readSpeed();
  bool ledOn = false; unsigned long lastBlink = 0;

  auto loadBlock = [&](uint32_t start) {
    f.seek(44 + start * 2);
    blkLen = f.read((uint8_t*)blk, BLK * 2) / 2;
    blkStart = start;
  };
  loadBlock(0);
  Serial.printf("Playing at %.2fx speed... (press PLAY to stop)\n", speed);

  while (pos < total - 1) {
    if (playBtn.pressed()) { Serial.println("Stopped."); break; }
    speed = 0.8f * speed + 0.2f * readSpeed();     // smooth knob changes

    for (int i = 0; i < FRAMES; i++) {
      uint32_t idx = (uint32_t)pos;
      if (idx + 1 >= total) { ioBuf[2 * i] = ioBuf[2 * i + 1] = 0; continue; }
      if (idx < blkStart || idx + 1 >= blkStart + blkLen) loadBlock(idx);
      float frac = pos - idx;
      float a = blk[idx - blkStart], b = blk[idx + 1 - blkStart];
      float s = (a + (b - a) * frac) * VOLUME;      // blend neighbors for smooth sound
      int32_t out = (int32_t)(s * 65536.0f);        // 16-bit -> 32-bit
      ioBuf[2 * i] = out; ioBuf[2 * i + 1] = out;   // same sound to both channels
      pos += speed;
    }
    size_t w; i2s_write(I2S_PORT, ioBuf, sizeof(ioBuf), &w, portMAX_DELAY);

    if (millis() - lastBlink > 200) { ledOn = !ledOn; digitalWrite(PIN_LED, ledOn); lastBlink = millis(); }
  }
  f.close();
  digitalWrite(PIN_LED, LOW);
  i2s_zero_dma_buffer(I2S_PORT);
  Serial.println("Done playing.");
}

// ---------------- Start-up ----------------
void setup() {
  Serial.begin(115200);
  delay(1500);                                     // time to open the Serial Monitor
  Serial.println("\n=== Voice Deck (Grove version) ===");

  pinMode(PIN_LED, OUTPUT);
  recBtn.begin(PIN_REC_BTN);
  playBtn.begin(PIN_PLAY_BTN);
  analogReadResolution(12);

  setupI2S();

  // Get the built-in memory ready (for saving) and the extra RAM (for recording).
  bool memoryOK = FFat.begin(true);                // true = set it up the first time
  if (memoryOK) Serial.printf("Built-in memory OK (%u KB free)\n", (unsigned)(FFat.freeBytes() / 1024));
  else Serial.println("Built-in memory failed. Check Tools > Partition Scheme.");

  recording = (int16_t*)ps_malloc(MAX_SAMPLES * 2);
  if (recording) Serial.printf("Recording RAM OK (%d seconds)\n", MAX_SECONDS);
  else Serial.println("Not enough RAM to record. Try a smaller MAX_SECONDS.");

  storageOK = memoryOK && recording;

  Serial.printf("Buttons: red = %s, green = %s   Knob: %d of 4095\n",
                recBtn.isDown() ? "PRESSED" : "up", playBtn.isDown() ? "PRESSED" : "up", analogRead(PIN_KNOB));

  // Mic check: shows sound levels on both I2S channels for one second.
  size_t got; long lvl[2] = {0, 0};
  for (int r = 0; r < 60; r++) {
    i2s_read(I2S_PORT, ioBuf, sizeof(ioBuf), &got, 100);
    for (int i = 0; i < (int)got / 8; i++)
      for (int c = 0; c < 2; c++) lvl[c] = max(lvl[c], (long)abs(ioBuf[2 * i + c] >> 16));
  }
  Serial.printf("Mic check: channel 0 = %ld, channel 1 = %ld (MIC_SLOT is %d)\n", lvl[0], lvl[1], MIC_SLOT);

  beep(880, 120);                                   // "I'm ready" beep
  for (int i = 0; i < 3; i++) { digitalWrite(PIN_LED, HIGH); delay(80); digitalWrite(PIN_LED, LOW); delay(80); }
  if (storageOK) Serial.println("Ready! Hold RECORD to record, press PLAY to listen, turn SPEED to change your voice.");
}

// ---------------- Main loop ----------------
void loop() {
  if (!storageOK) {                                 // fast blink = memory problem
    digitalWrite(PIN_LED, (millis() / 100) % 2);
    return;
  }
  if (recBtn.pressed()) record();
  if (playBtn.pressed()) play();
  delay(2);
}