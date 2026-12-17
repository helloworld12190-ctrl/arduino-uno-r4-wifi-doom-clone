#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Arduino_LED_Matrix.h>
#include <math.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C  // Change to 0x3D if needed

// Dual-Joystick + Shoot Button Pins
// OLED uses dedicated SDA / SCL pins (internally connected to Wire)
const int MOVE_X_PIN = A0;    // Left Joystick VRx (Strafe Left / Right)
const int MOVE_Y_PIN = A1;    // Left Joystick VRy (Walk Forward / Backward)
const int LOOK_X_PIN = A2;    // Right Joystick VRx (Turn Camera Left / Right)
const int SHOOT_BTN_PIN = 2;  // Dedicated Shoot Push Button (to GND)

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
ArduinoLEDMatrix matrix;
uint8_t ledFrame[8][12];

// Auto-calibrated joystick centers
int moveCenterX = 512;
int moveCenterY = 512;
int lookCenterX = 512;
const int JOY_DEADZONE = 70;

// 16x16 Multi-Room House Map
// 0 = Floor, 1 = Brick Wall, 2 = Wood Interior, 3 = Window, 4 = Sliding Door
const int MAP_W = 16;
const int MAP_H = 16;
const uint8_t houseMap[MAP_H][MAP_W] = {
  {1,1,3,1,1,1,3,1,1,3,1,1,1,3,1,1},
  {1,0,0,0,0,2,0,0,0,0,2,0,0,0,0,1},
  {3,0,0,0,0,4,0,0,0,0,4,0,0,0,0,3},
  {1,0,0,0,0,2,0,2,2,0,2,0,0,0,0,1},
  {1,2,2,4,2,2,0,0,0,0,2,2,4,2,2,1},
  {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1},
  {3,0,0,2,0,0,0,0,0,0,0,0,2,0,0,3},
  {1,0,0,2,0,0,2,4,2,0,0,0,2,0,0,1},
  {1,0,0,0,0,0,2,0,2,0,0,0,0,0,0,1},
  {1,0,0,0,0,0,2,0,2,0,0,0,0,0,0,1},
  {3,0,0,2,0,0,2,4,2,0,0,0,2,0,0,3},
  {1,2,4,2,2,0,0,0,0,0,0,2,2,4,2,1},
  {1,0,0,0,2,0,0,0,0,0,0,2,0,0,0,1},
  {3,0,0,0,4,0,0,0,0,0,0,4,0,0,0,3},
  {1,0,0,0,2,0,0,0,0,0,0,2,0,0,0,1},
  {1,1,3,1,1,1,3,1,1,3,1,1,1,3,1,1}
};

// Sliding Doors
struct Door {
  uint8_t x, y;
  float openAmount;  // 0.0 = closed, 1.0 = fully open
};
const int MAX_DOORS = 12;
Door doors[MAX_DOORS];
int numDoors = 0;

// Enemy Types: 0 = Walker, 1 = Runner, 2 = Brute
struct Enemy {
  float x, y;
  int hp;
  uint8_t type;
  bool alive;
  uint8_t hitFlash;
};
const int MAX_ENEMIES = 6;
Enemy enemies[MAX_ENEMIES];

// Pickups: 0 = Medkit, 1 = Ammo
struct Pickup {
  float x, y;
  uint8_t type;
  bool active;
};
const int MAX_PICKUPS = 4;
Pickup pickups[MAX_PICKUPS];

// Render list for depth-sorted sprites
struct RenderSprite {
  float dist;
  float x, y;
  uint8_t kind;     // 0-2: Enemy types, 3: Medkit, 4: Ammo
  uint8_t hitFlash;
};

// 12x12 Sprites (Outline mask + White fill)
const uint16_t SPR_WALKER_MASK[12] = {
  0x03C0, 0x07E0, 0x0FF0, 0x0FF0, 0x07E0, 0x03C0,
  0x0FF0, 0x1FF8, 0x1FF8, 0x07E0, 0x0660, 0x0E70
};
const uint16_t SPR_WALKER_FILL[12] = {
  0x0180, 0x03C0, 0x05A0, 0x07E0, 0x0240, 0x0180,
  0x07E0, 0x0FF0, 0x0BD0, 0x03C0, 0x0240, 0x0420
};

const uint16_t SPR_RUNNER_MASK[12] = {
  0x0C30, 0x0FF0, 0x07E0, 0x0FF0, 0x1FF8, 0x3FFC,
  0x1FF8, 0x0FF0, 0x07E0, 0x0DB0, 0x1818, 0x1818
};
const uint16_t SPR_RUNNER_FILL[12] = {
  0x0420, 0x07E0, 0x0240, 0x05A0, 0x0FF0, 0x1BD8,
  0x07E0, 0x03C0, 0x0240, 0x0420, 0x0810, 0x0810
};

const uint16_t SPR_BRUTE_MASK[12] = {
  0x07E0, 0x0FF0, 0x1FF8, 0x3FFC, 0x7FFE, 0x7FFE,
  0x7FFE, 0x3FFC, 0x1FF8, 0x1FF8, 0x1E78, 0x3E7C
};
const uint16_t SPR_BRUTE_FILL[12] = {
  0x03C0, 0x05A0, 0x0FF0, 0x1BD8, 0x3FF8, 0x399C,
  0x37EC, 0x1FF8, 0x0E70, 0x0E70, 0x0C30, 0x1C38
};

const uint16_t SPR_MED_MASK[12] = {
  0x0000, 0x0000, 0x0000, 0x0000, 0x07E0, 0x0FF0,
  0x0FF0, 0x0FF0, 0x0FF0, 0x0FF0, 0x07E0, 0x0000
};
const uint16_t SPR_MED_FILL[12] = {
  0x0000, 0x0000, 0x0000, 0x0000, 0x03C0, 0x0660,
  0x0660, 0x0420, 0x0660, 0x07E0, 0x03C0, 0x0000
};

const uint16_t SPR_AMMO_MASK[12] = {
  0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0FF0,
  0x1FF8, 0x1FF8, 0x1FF8, 0x1FF8, 0x0FF0, 0x0000
};
const uint16_t SPR_AMMO_FILL[12] = {
  0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x07E0,
  0x0D50, 0x0D50, 0x0FF0, 0x07E0, 0x03C0, 0x0000
};

// Game state
enum GameState { STATE_TITLE, STATE_PLAYING, STATE_GAMEOVER };
GameState gameState = STATE_TITLE;

float playerX = 2.5f;
float playerY = 2.5f;
float playerAngle = 0.0f;
float bobPhase = 0.0f;

int playerHP = 5;
const int MAX_HP = 5;
int ammo = 6;
const int MAX_AMMO = 6;
int reserveAmmo = 18;

int wave = 1;
int kills = 0;
int waveKillsLeft = 5;

// Timers & feedback
bool lastBtnState = HIGH;
unsigned long btnPressTime = 0;
uint8_t muzzleFlash = 0;
uint8_t reloadTimer = 0;
uint8_t hitMarkerTimer = 0;
uint8_t damageFlash = 0;
uint8_t damageCooldown = 0;
uint8_t waveBannerTimer = 0;
uint32_t frameCounter = 0;

// Full 128-column Z-buffer
float zBuffer[SCREEN_WIDTH];

// Safe integer helpers
inline int iMin(int a, int b) { return (a < b) ? a : b; }
inline int iMax(int a, int b) { return (a > b) ? a : b; }
inline int iClamp(int v, int lo, int hi) { return (v < lo) ? lo : ((v > hi) ? hi : v); }

// Prototypes
void initDoors();
int getDoorIndex(int x, int y);
bool isWalkable(float x, float y);
void startNewGame();
void startWave(int w);
void spawnEnemy(int idx);
void spawnPickup(float x, float y, uint8_t type);
float readNormalizedAxis(int pin, int center);
void handleInput();
void fireWeapon();
void updateDoors();
void updateEnemies();
void updatePickups();
bool sampleWallPixel(uint8_t tile, int tx, int ty, int side, float dist, int sx, int sy);
void render3D();
void renderSprites();
void drawWeapon();
void drawHUD();
void updateLEDMatrix();
void drawTitleScreen();
void drawGameOverScreen();

void setup() {
  pinMode(SHOOT_BTN_PIN, INPUT_PULLUP);
  matrix.begin();

  // Wire automatically uses the dedicated SDA & SCL pins on UNO R4 WiFi
  Wire.begin();
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    for (;;);
  }

  // 400kHz Fast Mode I2C (change to 800000 for even higher FPS)
  Wire.setClock(400000);

  // Auto-calibrate resting center of both joysticks
  long mx = 0, my = 0, lx = 0;
  for (int i = 0; i < 16; i++) {
    mx += analogRead(MOVE_X_PIN);
    my += analogRead(MOVE_Y_PIN);
    lx += analogRead(LOOK_X_PIN);
    delay(2);
  }
  moveCenterX = mx / 16;
  moveCenterY = my / 16;
  lookCenterX = lx / 16;

  // Use unused A3 pin for random seed
  randomSeed(analogRead(A3) ^ micros());
  initDoors();
}

void loop() {
  frameCounter++;

  if (gameState == STATE_TITLE) {
    drawTitleScreen();
    updateLEDMatrix();
    if (digitalRead(SHOOT_BTN_PIN) == LOW) {
      delay(220);
      startNewGame();
    }
    delay(20);
    return;
  }

  if (gameState == STATE_GAMEOVER) {
    drawGameOverScreen();
    updateLEDMatrix();
    if (digitalRead(SHOOT_BTN_PIN) == LOW) {
      delay(220);
      startNewGame();
    }
    delay(20);
    return;
  }

  // Playing loop
  handleInput();
  updateDoors();
  updateEnemies();
  updatePickups();

  display.clearDisplay();
  render3D();
  renderSprites();
  drawWeapon();
  drawHUD();
  display.display();

  updateLEDMatrix();

  if (muzzleFlash > 0) muzzleFlash--;
  if (hitMarkerTimer > 0) hitMarkerTimer--;
  if (damageFlash > 0) damageFlash--;
  if (damageCooldown > 0) damageCooldown--;
  if (waveBannerTimer > 0) waveBannerTimer--;
  if (reloadTimer > 0) {
    reloadTimer--;
    if (reloadTimer == 0) {
      int needed = MAX_AMMO - ammo;
      int load = iMin(needed, reserveAmmo);
      ammo += load;
      reserveAmmo -= load;
    }
  }
}

void initDoors() {
  numDoors = 0;
  for (int y = 0; y < MAP_H; y++) {
    for (int x = 0; x < MAP_W; x++) {
      if (houseMap[y][x] == 4 && numDoors < MAX_DOORS) {
        doors[numDoors].x = x;
        doors[numDoors].y = y;
        doors[numDoors].openAmount = 0.0f;
        numDoors++;
      }
    }
  }
}

int getDoorIndex(int x, int y) {
  for (int i = 0; i < numDoors; i++) {
    if (doors[i].x == x && doors[i].y == y) return i;
  }
  return -1;
}

bool isWalkable(float x, float y) {
  int mx = (int)x;
  int my = (int)y;
  if (mx < 0 || mx >= MAP_W || my < 0 || my >= MAP_H) return false;
  uint8_t tile = houseMap[my][mx];
  if (tile == 0) return true;
  if (tile == 4) {
    int di = getDoorIndex(mx, my);
    return (di != -1 && doors[di].openAmount > 0.65f);
  }
  return false;
}

void startNewGame() {
  playerX = 2.5f;
  playerY = 2.5f;
  playerAngle = 0.0f;
  playerHP = MAX_HP;
  ammo = MAX_AMMO;
  reserveAmmo = 18;
  kills = 0;
  muzzleFlash = 0;
  reloadTimer = 0;
  damageFlash = 0;
  damageCooldown = 0;
  hitMarkerTimer = 0;

  for (int i = 0; i < numDoors; i++) doors[i].openAmount = 0.0f;
  for (int i = 0; i < MAX_PICKUPS; i++) pickups[i].active = false;

  spawnPickup(7.5f, 5.5f, 1);

  gameState = STATE_PLAYING;
  startWave(1);
}

void startWave(int w) {
  wave = w;
  waveKillsLeft = 4 + w * 2;
  waveBannerTimer = 45;
  int activeCount = iMin(MAX_ENEMIES, 2 + w);
  for (int i = 0; i < MAX_ENEMIES; i++) {
    if (i < activeCount) {
      spawnEnemy(i);
    } else {
      enemies[i].alive = false;
    }
  }
}

void spawnEnemy(int idx) {
  for (int tries = 0; tries < 60; tries++) {
    int rx = random(1, MAP_W - 1);
    int ry = random(1, MAP_H - 1);
    if (houseMap[ry][rx] == 0) {
      float ex = rx + 0.5f;
      float ey = ry + 0.5f;
      if (hypotf(ex - playerX, ey - playerY) > 4.5f) {
        enemies[idx].x = ex;
        enemies[idx].y = ey;
        enemies[idx].alive = true;
        enemies[idx].hitFlash = 0;

        int roll = random(0, 100);
        if (wave >= 2 && roll < 22) {
          enemies[idx].type = 2;  // Brute
          enemies[idx].hp = 4;
        } else if (roll < 55) {
          enemies[idx].type = 1;  // Runner
          enemies[idx].hp = 1;
        } else {
          enemies[idx].type = 0;  // Walker
          enemies[idx].hp = 2;
        }
        return;
      }
    }
  }
  enemies[idx].x = 13.5f;
  enemies[idx].y = 13.5f;
  enemies[idx].type = 0;
  enemies[idx].hp = 2;
  enemies[idx].alive = true;
  enemies[idx].hitFlash = 0;
}

void spawnPickup(float x, float y, uint8_t type) {
  for (int i = 0; i < MAX_PICKUPS; i++) {
    if (!pickups[i].active) {
      pickups[i].x = x;
      pickups[i].y = y;
      pickups[i].type = type;
      pickups[i].active = true;
      return;
    }
  }
}

float readNormalizedAxis(int pin, int center) {
  int raw = analogRead(pin) - center;
  if (abs(raw) <= JOY_DEADZONE) return 0.0f;
  float norm = (float)(raw - (raw > 0 ? JOY_DEADZONE : -JOY_DEADZONE)) / (512.0f - JOY_DEADZONE);
  if (norm > 1.0f) norm = 1.0f;
  if (norm < -1.0f) norm = -1.0f;
  return norm;
}

void handleInput() {
  // 1. RIGHT JOYSTICK: Camera Turn Left / Right Only
  float lookX = readNormalizedAxis(LOOK_X_PIN, lookCenterX);
  if (lookX != 0.0f) {
    playerAngle += lookX * 0.11f;
  }

  // 2. LEFT JOYSTICK: Forward/Back + Strafe Left/Right
  float strafeInput = readNormalizedAxis(MOVE_X_PIN, moveCenterX);
  float forwardInput = -readNormalizedAxis(MOVE_Y_PIN, moveCenterY);  // Push up = forward

  if (strafeInput != 0.0f || forwardInput != 0.0f) {
    // Normalize diagonal movement so strafing diagonally isn't faster
    float mag = hypotf(strafeInput, forwardInput);
    if (mag > 1.0f) {
      strafeInput /= mag;
      forwardInput /= mag;
    }

    float speed = 0.14f;
    float cosA = cosf(playerAngle);
    float sinA = sinf(playerAngle);

    // Forward vector = (cosA, sinA), Right strafe vector = (-sinA, cosA)
    float dx = (cosA * forwardInput - sinA * strafeInput) * speed;
    float dy = (sinA * forwardInput + cosA * strafeInput) * speed;

    float marginX = (dx > 0) ? 0.22f : -0.22f;
    float marginY = (dy > 0) ? 0.22f : -0.22f;

    bool moved = false;
    if (isWalkable(playerX + dx + marginX, playerY)) {
      playerX += dx;
      moved = true;
    }
    if (isWalkable(playerX, playerY + dy + marginY)) {
      playerY += dy;
      moved = true;
    }
    if (moved) {
      bobPhase += 0.35f;
    }
  }

  // 3. DEDICATED SHOOT BUTTON: Tap to fire, hold 0.5s to reload
  bool btnState = digitalRead(SHOOT_BTN_PIN);
  if (btnState == LOW && lastBtnState == HIGH) {
    btnPressTime = millis();
    fireWeapon();
  } else if (btnState == LOW && reloadTimer == 0 && ammo < MAX_AMMO && reserveAmmo > 0) {
    if (millis() - btnPressTime > 500) {
      reloadTimer = 18;
    }
  }
  lastBtnState = btnState;
}

void fireWeapon() {
  if (reloadTimer > 0) return;

  if (ammo <= 0) {
    if (reserveAmmo > 0) reloadTimer = 18;
    return;
  }

  ammo--;
  muzzleFlash = 4;

  if (ammo == 0 && reserveAmmo > 0) {
    reloadTimer = 18;
  }

  float dirX = cosf(playerAngle);
  float dirY = sinf(playerAngle);
  float planeX = -dirY * 0.66f;
  float planeY = dirX * 0.66f;
  float invDet = 1.0f / (planeX * dirY - dirX * planeY);

  int hitIdx = -1;
  float closestDist = 999.0f;

  for (int i = 0; i < MAX_ENEMIES; i++) {
    if (!enemies[i].alive) continue;
    float sx = enemies[i].x - playerX;
    float sy = enemies[i].y - playerY;

    float transformX = invDet * (dirY * sx - dirX * sy);
    float transformY = invDet * (-planeY * sx + planeX * sy);

    if (transformY > 0.25f && transformY < zBuffer[SCREEN_WIDTH / 2]) {
      int screenX = (int)((SCREEN_WIDTH / 2.0f) * (1.0f + transformX / transformY));
      int hitRadius = iMax(6, (int)(26.0f / transformY));

      if (abs(screenX - SCREEN_WIDTH / 2) <= hitRadius && transformY < closestDist) {
        closestDist = transformY;
        hitIdx = i;
      }
    }
  }

  if (hitIdx != -1) {
    hitMarkerTimer = 5;
    enemies[hitIdx].hp--;
    enemies[hitIdx].hitFlash = 4;

    float kx = enemies[hitIdx].x + dirX * 0.35f;
    float ky = enemies[hitIdx].y + dirY * 0.35f;
    if (isWalkable(kx, enemies[hitIdx].y)) enemies[hitIdx].x = kx;
    if (isWalkable(enemies[hitIdx].x, ky)) enemies[hitIdx].y = ky;

    if (enemies[hitIdx].hp <= 0) {
      kills++;
      waveKillsLeft--;

      int dropRoll = random(0, 100);
      if (enemies[hitIdx].type == 2 || dropRoll < 38) {
        uint8_t dropType = (playerHP <= 2 && random(0, 2) == 0) ? 0 : 1;
        spawnPickup(enemies[hitIdx].x, enemies[hitIdx].y, dropType);
      }

      if (waveKillsLeft <= 0) {
        startWave(wave + 1);
      } else {
        spawnEnemy(hitIdx);
      }
    }
  }
}

void updateDoors() {
  for (int i = 0; i < numDoors; i++) {
    float dx = (doors[i].x + 0.5f) - playerX;
    float dy = (doors[i].y + 0.5f) - playerY;
    float dist = hypotf(dx, dy);

    bool entityNear = (dist < 2.1f);
    if (!entityNear) {
      for (int e = 0; e < MAX_ENEMIES; e++) {
        if (!enemies[e].alive) continue;
        if (hypotf((doors[i].x + 0.5f) - enemies[e].x, (doors[i].y + 0.5f) - enemies[e].y) < 1.5f) {
          entityNear = true;
          break;
        }
      }
    }

    if (entityNear) {
      doors[i].openAmount += 0.12f;
      if (doors[i].openAmount > 1.0f) doors[i].openAmount = 1.0f;
    } else if (dist > 2.3f) {
      doors[i].openAmount -= 0.06f;
      if (doors[i].openAmount < 0.0f) doors[i].openAmount = 0.0f;
    }
  }
}

void updateEnemies() {
  for (int i = 0; i < MAX_ENEMIES; i++) {
    if (!enemies[i].alive) continue;
    if (enemies[i].hitFlash > 0) enemies[i].hitFlash--;

    float dx = playerX - enemies[i].x;
    float dy = playerY - enemies[i].y;
    float dist = hypotf(dx, dy);

    if (dist > 0.55f) {
      float speed = 0.032f + (wave * 0.004f);
      if (enemies[i].type == 1) speed *= 1.45f;
      if (enemies[i].type == 2) speed *= 0.72f;

      float nx = enemies[i].x + (dx / dist) * speed;
      float ny = enemies[i].y + (dy / dist) * speed;

      if (isWalkable(nx, enemies[i].y)) enemies[i].x = nx;
      if (isWalkable(enemies[i].x, ny)) enemies[i].y = ny;
    } else if (damageCooldown == 0) {
      playerHP--;
      damageFlash = 6;
      damageCooldown = 28;
      if (playerHP <= 0) {
        gameState = STATE_GAMEOVER;
        return;
      }
      spawnEnemy(i);
    }
  }
}

void updatePickups() {
  for (int i = 0; i < MAX_PICKUPS; i++) {
    if (!pickups[i].active) continue;
    if (hypotf(pickups[i].x - playerX, pickups[i].y - playerY) < 0.7f) {
      if (pickups[i].type == 0) {
        if (playerHP < MAX_HP) {
          playerHP = iMin(MAX_HP, playerHP + 2);
          pickups[i].active = false;
        }
      } else {
        reserveAmmo = iMin(36, reserveAmmo + 8);
        pickups[i].active = false;
      }
    }
  }
}

bool sampleWallPixel(uint8_t tile, int tx, int ty, int side, float dist, int sx, int sy) {
  bool lit = true;

  if (tile == 1) {
    bool mortarH = (ty % 4 == 0);
    int offset = ((ty / 4) & 1) ? 4 : 0;
    bool mortarV = (((tx + offset) % 8) == 0);
    lit = !(mortarH || mortarV);
  } else if (tile == 2) {
    if (ty == 0 || ty == 15 || ty == 13) lit = false;
    else if (tx % 4 == 0) lit = false;
    else lit = true;
  } else if (tile == 3) {
    if (tx <= 1 || tx >= 14 || ty <= 2 || ty >= 13) lit = true;
    else if (tx == 7 || tx == 8 || ty == 7 || ty == 8) lit = true;
    else lit = ((tx + ty) == 10 || (tx + ty) == 15);
  } else if (tile == 4) {
    if (tx == 0 || tx == 15 || ty == 0 || ty == 15) lit = false;
    else if (tx == 12 && ty >= 7 && ty <= 9) lit = false;
    else if ((tx >= 3 && tx <= 10) && ((ty >= 2 && ty <= 6) || (ty >= 9 && ty <= 13))) lit = ((sx + sy) & 1) == 0;
    else lit = true;
  }

  if (!lit) return false;

  if (dist > 8.5f) return ((sx & 1) == 0 && (sy & 1) == 0);
  else if (side == 1 || dist > 5.0f) return ((sx + sy) & 1) == 0;
  return true;
}

void render3D() {
  float dirX = cosf(playerAngle);
  float dirY = sinf(playerAngle);
  float planeX = -dirY * 0.66f;
  float planeY = dirX * 0.66f;

  int shakeY = (muzzleFlash > 2 || damageFlash > 3) ? ((frameCounter & 1) ? 2 : -2) : 0;

  for (int x = 0; x < SCREEN_WIDTH; x++) {
    float cameraX = 2.0f * x / (float)SCREEN_WIDTH - 1.0f;
    float rayDirX = dirX + planeX * cameraX;
    float rayDirY = dirY + planeY * cameraX;

    int mapX = (int)playerX;
    int mapY = (int)playerY;

    float deltaDistX = (rayDirX == 0.0f) ? 1e30f : fabsf(1.0f / rayDirX);
    float deltaDistY = (rayDirY == 0.0f) ? 1e30f : fabsf(1.0f / rayDirY);

    int stepX, stepY;
    float sideDistX, sideDistY;

    if (rayDirX < 0) {
      stepX = -1;
      sideDistX = (playerX - mapX) * deltaDistX;
    } else {
      stepX = 1;
      sideDistX = (mapX + 1.0f - playerX) * deltaDistX;
    }

    if (rayDirY < 0) {
      stepY = -1;
      sideDistY = (playerY - mapY) * deltaDistY;
    } else {
      stepY = 1;
      sideDistY = (mapY + 1.0f - playerY) * deltaDistY;
    }

    int hit = 0;
    int side = 0;
    uint8_t hitTile = 1;
    float wallX = 0.0f;
    float perpWallDist = 10.0f;

    for (int steps = 0; steps < 28 && !hit; steps++) {
      if (sideDistX < sideDistY) {
        sideDistX += deltaDistX;
        mapX += stepX;
        side = 0;
      } else {
        sideDistY += deltaDistY;
        mapY += stepY;
        side = 1;
      }

      if (mapX < 0 || mapX >= MAP_W || mapY < 0 || mapY >= MAP_H) {
        hit = 1;
        hitTile = 1;
        break;
      }

      uint8_t tile = houseMap[mapY][mapX];
      if (tile > 0) {
        perpWallDist = (side == 0) ? (sideDistX - deltaDistX) : (sideDistY - deltaDistY);
        if (perpWallDist < 0.08f) perpWallDist = 0.08f;

        wallX = (side == 0) ? (playerY + perpWallDist * rayDirY) : (playerX + perpWallDist * rayDirX);
        wallX -= floorf(wallX);

        if (tile == 4) {
          int di = getDoorIndex(mapX, mapY);
          float openAmt = (di != -1) ? doors[di].openAmount : 0.0f;
          if (wallX < openAmt) continue;
          wallX -= openAmt;
        }

        hit = 1;
        hitTile = tile;
      }
    }

    zBuffer[x] = perpWallDist;

    int lineHeight = (int)(SCREEN_HEIGHT / perpWallDist);
    int rawStart = -lineHeight / 2 + SCREEN_HEIGHT / 2 + shakeY;
    int rawEnd = lineHeight / 2 + SCREEN_HEIGHT / 2 + shakeY;

    int drawStart = iClamp(rawStart, 0, SCREEN_HEIGHT - 1);
    int drawEnd = iClamp(rawEnd, 0, SCREEN_HEIGHT - 1);

    int tx = iClamp((int)(wallX * 16.0f), 0, 15);

    for (int y = drawStart; y <= drawEnd; y++) {
      int ty = ((y - rawStart) * 16) / (lineHeight > 0 ? lineHeight : 1);
      ty = iClamp(ty, 0, 15);
      if (sampleWallPixel(hitTile, tx, ty, side, perpWallDist, x, y)) {
        display.drawPixel(x, y, SSD1306_WHITE);
      }
    }

    if ((x & 3) == 0) {
      for (int y = drawEnd + 3; y < SCREEN_HEIGHT; y += 6) {
        if (((x + y + (int)(playerX * 8) + (int)(playerY * 8)) & 3) == 0) {
          display.drawPixel(x, y, SSD1306_WHITE);
        }
      }
    }
  }
}

void renderSprites() {
  RenderSprite list[MAX_ENEMIES + MAX_PICKUPS];
  int count = 0;

  for (int i = 0; i < MAX_ENEMIES; i++) {
    if (!enemies[i].alive) continue;
    float dx = enemies[i].x - playerX;
    float dy = enemies[i].y - playerY;
    list[count++] = { dx * dx + dy * dy, enemies[i].x, enemies[i].y, enemies[i].type, enemies[i].hitFlash };
  }
  for (int i = 0; i < MAX_PICKUPS; i++) {
    if (!pickups[i].active) continue;
    float dx = pickups[i].x - playerX;
    float dy = pickups[i].y - playerY;
    list[count++] = { dx * dx + dy * dy, pickups[i].x, pickups[i].y, (uint8_t)(3 + pickups[i].type), 0 };
  }

  for (int i = 0; i < count - 1; i++) {
    for (int j = i + 1; j < count; j++) {
      if (list[j].dist > list[i].dist) {
        RenderSprite tmp = list[i];
        list[i] = list[j];
        list[j] = tmp;
      }
    }
  }

  float dirX = cosf(playerAngle);
  float dirY = sinf(playerAngle);
  float planeX = -dirY * 0.66f;
  float planeY = dirX * 0.66f;
  float invDet = 1.0f / (planeX * dirY - dirX * planeY);

  for (int i = 0; i < count; i++) {
    float sx = list[i].x - playerX;
    float sy = list[i].y - playerY;

    float transformX = invDet * (dirY * sx - dirX * sy);
    float transformY = invDet * (-planeY * sx + planeX * sy);
    if (transformY <= 0.2f) continue;

    int spriteScreenX = (int)((SCREEN_WIDTH / 2.0f) * (1.0f + transformX / transformY));
    int spriteSize = abs((int)(SCREEN_HEIGHT / transformY));
    if (list[i].kind == 2) spriteSize = (int)(spriteSize * 1.15f);

    int vShift = 0;
    if (list[i].kind >= 3) {
      vShift = (int)(sinf(frameCounter * 0.25f) * 2.0f) + spriteSize / 6;
    }

    int rawStartY = -spriteSize / 2 + SCREEN_HEIGHT / 2 + vShift;
    int rawEndY = spriteSize / 2 + SCREEN_HEIGHT / 2 + vShift;
    int drawStartY = iClamp(rawStartY, 0, SCREEN_HEIGHT - 1);
    int drawEndY = iClamp(rawEndY, 0, SCREEN_HEIGHT - 1);

    int rawStartX = -spriteSize / 2 + spriteScreenX;
    int rawEndX = spriteSize / 2 + spriteScreenX;
    int drawStartX = iClamp(rawStartX, 0, SCREEN_WIDTH - 1);
    int drawEndX = iClamp(rawEndX, 0, SCREEN_WIDTH - 1);

    const uint16_t* maskPtr = SPR_WALKER_MASK;
    const uint16_t* fillPtr = SPR_WALKER_FILL;
    if (list[i].kind == 1) { maskPtr = SPR_RUNNER_MASK; fillPtr = SPR_RUNNER_FILL; }
    else if (list[i].kind == 2) { maskPtr = SPR_BRUTE_MASK; fillPtr = SPR_BRUTE_FILL; }
    else if (list[i].kind == 3) { maskPtr = SPR_MED_MASK; fillPtr = SPR_MED_FILL; }
    else if (list[i].kind == 4) { maskPtr = SPR_AMMO_MASK; fillPtr = SPR_AMMO_FILL; }

    for (int stripe = drawStartX; stripe <= drawEndX; stripe++) {
      if (transformY >= zBuffer[stripe]) continue;
      int tx = ((stripe - rawStartX) * 12) / (spriteSize > 0 ? spriteSize : 1);
      if (tx < 0 || tx >= 12) continue;
      uint16_t bit = (1 << (11 - tx));

      for (int y = drawStartY; y <= drawEndY; y++) {
        int ty = ((y - rawStartY) * 12) / (spriteSize > 0 ? spriteSize : 1);
        if (ty < 0 || ty >= 12) continue;

        if (maskPtr[ty] & bit) {
          bool isWhite = (fillPtr[ty] & bit) != 0;
          if (list[i].hitFlash > 0) isWhite = true;
          display.drawPixel(stripe, y, isWhite ? SSD1306_WHITE : SSD1306_BLACK);
        }
      }
    }
  }
}

void drawWeapon() {
  int bobX = (int)(cosf(bobPhase) * 3.0f);
  int bobY = (int)(fabsf(sinf(bobPhase)) * 3.0f);
  int recoilY = (muzzleFlash > 0) ? (muzzleFlash * 2) : 0;
  int reloadDip = (reloadTimer > 0) ? (14 - abs((int)reloadTimer - 9)) : 0;

  int gx = 64 + bobX;
  int gy = 46 + bobY + recoilY + reloadDip;

  if (muzzleFlash > 1) {
    display.fillCircle(gx, gy - 5, 5 + muzzleFlash, SSD1306_WHITE);
    display.drawLine(gx - 12, gy - 5, gx + 12, gy - 5, SSD1306_WHITE);
    display.drawLine(gx, gy - 14, gx, gy + 2, SSD1306_WHITE);
  }

  display.fillRect(gx - 7, gy, 14, 22, SSD1306_BLACK);
  display.drawRect(gx - 6, gy, 5, 16, SSD1306_WHITE);
  display.drawRect(gx + 1, gy, 5, 16, SSD1306_WHITE);
  display.fillRect(gx - 9, gy + 12, 18, 12, SSD1306_BLACK);
  display.drawRect(gx - 8, gy + 12, 16, 12, SSD1306_WHITE);
}

void drawHUD() {
  int spread = (muzzleFlash > 0) ? 4 : 2;
  display.drawFastHLine(64 - spread - 3, 32, 3, SSD1306_INVERSE);
  display.drawFastHLine(64 + spread + 1, 32, 3, SSD1306_INVERSE);
  display.drawFastVLine(64, 32 - spread - 3, 3, SSD1306_INVERSE);
  display.drawFastVLine(64, 32 + spread + 1, 3, SSD1306_INVERSE);

  if (hitMarkerTimer > 0) {
    display.drawLine(60, 28, 62, 30, SSD1306_WHITE);
    display.drawLine(68, 28, 66, 30, SSD1306_WHITE);
    display.drawLine(60, 36, 62, 34, SSD1306_WHITE);
    display.drawLine(68, 36, 66, 34, SSD1306_WHITE);
  }

  if (damageFlash > 0) {
    display.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
    display.drawRect(1, 1, SCREEN_WIDTH - 2, SCREEN_HEIGHT - 2, SSD1306_WHITE);
  }

  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  display.fillRect(0, 0, 34, 9, SSD1306_BLACK);
  display.setCursor(1, 1);
  display.print("HP");
  for (int i = 0; i < MAX_HP; i++) {
    if (i < playerHP) display.fillRect(15 + i * 3, 2, 2, 5, SSD1306_WHITE);
    else display.drawPixel(15 + i * 3, 4, SSD1306_WHITE);
  }

  display.fillRect(42, 0, 44, 9, SSD1306_BLACK);
  display.setCursor(44, 1);
  display.print("W");
  display.print(wave);
  display.print(" K:");
  display.print(kills);

  display.fillRect(92, 0, 36, 9, SSD1306_BLACK);
  display.setCursor(94, 1);
  if (reloadTimer > 0) {
    display.print("RLD..");
  } else {
    display.print(ammo);
    display.print("/");
    display.print(reserveAmmo);
  }

  if (waveBannerTimer > 0) {
    display.fillRect(36, 14, 56, 12, SSD1306_BLACK);
    display.drawRect(36, 14, 56, 12, SSD1306_WHITE);
    display.setCursor(46, 16);
    display.print("WAVE ");
    display.print(wave);
  }
}

void updateLEDMatrix() {
  memset(ledFrame, 0, sizeof(ledFrame));

  if (gameState != STATE_PLAYING) {
    uint8_t on = ((frameCounter / 10) & 1);
    for (int x = 3; x <= 8; x++) ledFrame[3][x] = on;
    for (int y = 1; y <= 6; y++) ledFrame[y][5] = on;
    matrix.renderBitmap(ledFrame, 8, 12);
    return;
  }

  if (damageFlash > 2) {
    memset(ledFrame, 1, sizeof(ledFrame));
    matrix.renderBitmap(ledFrame, 8, 12);
    return;
  }

  ledFrame[4][5] = ((frameCounter / 6) & 1);

  float ca = cosf(playerAngle);
  float sa = sinf(playerAngle);

  for (int i = 0; i < MAX_ENEMIES; i++) {
    if (!enemies[i].alive) continue;
    float dx = enemies[i].x - playerX;
    float dy = enemies[i].y - playerY;

    float forward = dx * ca + dy * sa;
    float right = -dx * sa + dy * ca;

    int col = 5 + (int)roundf(right * 0.75f);
    int row = 4 - (int)roundf(forward * 0.75f);

    if (col >= 0 && col < 12 && row >= 0 && row < 8) {
      ledFrame[row][col] = 1;
    }
  }

  if (muzzleFlash > 1) {
    ledFrame[0][4] = 1;
    ledFrame[0][5] = 1;
    ledFrame[0][6] = 1;
  }

  matrix.renderBitmap(ledFrame, 8, 12);
}

void drawTitleScreen() {
  display.clearDisplay();
  display.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, SSD1306_WHITE);
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(16, 8);
  display.println("HOUSE 3D");

  display.setTextSize(1);
  display.setCursor(18, 28);
  display.println("DUAL-STICK R4");

  display.drawFastHLine(12, 40, 104, SSD1306_WHITE);
  display.setCursor(10, 46);
  if ((frameCounter / 10) & 1) {
    display.println("PRESS BUTTON TO PLAY");
  }
  display.display();
}

void drawGameOverScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(10, 8);
  display.println("GAME OVER");

  display.setTextSize(1);
  display.setCursor(32, 30);
  display.print("Wave: ");
  display.print(wave);
  display.print("  K:");
  display.println(kills);

  display.setCursor(10, 48);
  display.println("Press Btn to Restart");
  display.display();
}