# ESP32-C3 Game Console (ESP-IDF v6.0.2 + FreeRTOS + LCD1602 I2C + Buzzer + NVS)

Hệ thống máy chơi game cầm tay **9 trò chơi** viết bằng ngôn ngữ **C** trên nền tảng **ESP-IDF v6.0.2** và **FreeRTOS** cho vi điều khiển **ESP32-C3**, sử dụng màn hình **LCD 16x2 giao tiếp I2C (PCF8574 @ 400 kHz)**, **3 nút nhấn vật lý** dùng ngắt ngoài (GPIO ISR), **còi Buzzer thụ động (PWM LEDC)** và **Ví tiền chung `$` lưu bền vững trên NVS Flash**.

---

## 1. Cấu trúc thư mục & File mã nguồn

| Đường dẫn | Vai trò chi tiết |
|---|---|
| `CMakeLists.txt` | File cấu hình gốc CMake của ESP-IDF (`project(esp32c3_game_console)`). |
| `sdkconfig.defaults` | Target `esp32c3`, `CONFIG_FREERTOS_HZ=1000`, `CONFIG_FREERTOS_TIMER_TASK_PRIORITY=6`, `CONFIG_FREERTOS_TIMER_QUEUE_LENGTH=16`, `CONFIG_FREERTOS_IN_IRAM=y`. |
| `main/Kconfig.projbuild` | Menu cấu hình trong `idf.py menuconfig`: chân I2C, địa chỉ LCD, chân 3 nút nhấn, timeout RPS, chân Buzzer PWM (`-1` để tắt). |
| `main/game_manager.h` | Khai báo enum/struct của 9 game, Ví tiền chung, âm thanh SFX, handle FreeRTOS và helper dùng chung. |
| `main/main.c` | Khởi tạo NVS/RTOS objects, GPIO ISR, `button_task`, Menu 9 game, `GAME_task` (event queue thống nhất + timer token), `LCD_task` (dirty-diff), `storage_task` (lưu NVS có debounce). |
| `main/game_sound.c` | `sound_task` và trình điều khiển PWM LEDC phát 8 hiệu ứng âm thanh 8-bit non-blocking cho Buzzer. |
| `main/game_rps.c` | **Game 1: Rock - Paper - Scissors** (`+$10`/level qua màn). |
| `main/game_memory.c` | **Game 2: Memory Sequence** (`+$5×level` + `+$25` phá đảo). |
| `main/game_shooter.c` | **Game 3: Brick Shooter** (`task_bullet` + `task_quiz`, `+$1`/cột + `+$5`/level). |
| `main/game_dino.c` | **Game 4: Dino Run** (animation 2 frame, nhảy/cúi/dash, `+$2`/coin, `+$10`/level). |
| `main/game_mole.c` | **Game 5: Whack-a-Mole** (3 hang, Chuột vàng `+$3`, Bom thua ngay, `+$10`/level). |
| `main/game_rush.c` | **Game 6: Highway Rush** (4 làn sub-cell, Nitro x2 tiền, `+$10`/level). |
| `main/game_rhythm.c` | **Game 7: Rhythm Beat** (3 đường ray, Combo `x1/x2/x3`, nốt `$`, 3 mạng `♥`, `+$15`/level). |
| `main/game_flappy.c` | **Game 8: Flappy Cave** (4 độ cao sub-cell, `+$1`/cột, `+$3`/coin, `+$10`/5 cột). |
| `main/game_slots.c` | **Game 9: Lucky 777 Slots** (đặt cược `$5/$10/$20` từ Ví chung, nổ hũ `777` `x20`). |
| `components/clcd_i2c/` | Driver LCD 16x2 PCF8574 qua `driver/i2c_master.h` tốc độ `400 kHz`. |
| `components/game_symbols/` | Bộ glyph CGRAM 5x8 riêng cho Menu và từng game trong 9 trò chơi. |

---

## 2. Sơ đồ đấu dây mặc định (`idf.py menuconfig`)

| Thiết bị | Chân trên module | Chân ESP32-C3 | Cấu hình Kconfig | Ghi chú |
|---|---|---|---|---|
| LCD I2C | `GND` / `VCC` | `GND` / `5V` | — | Chỉnh biến trở tương phản sau module |
| LCD I2C | `SDA` | `GPIO4` | `CONFIG_GAME_I2C_SDA_GPIO` | Internal pull-up bật, tốc độ `400 kHz` |
| LCD I2C | `SCL` | `GPIO5` | `CONFIG_GAME_I2C_SCL_GPIO` | Tự dò `0x27` / `0x3F` |
| Nút 0 (`BTN0`) | Thường hở xuống `GND` | `GPIO0` | `CONFIG_GAME_BTN_0_GPIO` | Ngắt cạnh xuống `GPIO_INTR_NEGEDGE` |
| Nút 1 (`BTN1`) | Thường hở xuống `GND` | `GPIO1` | `CONFIG_GAME_BTN_1_GPIO` | Ngắt cạnh xuống `GPIO_INTR_NEGEDGE` |
| Nút 2 (`BTN2`) | Thường hở xuống `GND` | `GPIO3` | `CONFIG_GAME_BTN_2_GPIO` | Ngắt cạnh xuống `GPIO_INTR_NEGEDGE` |
| Buzzer thụ động | Chân `+` (chân `-` nối `GND`) | `GPIO6` | `CONFIG_GAME_BUZZER_GPIO` | PWM LEDC (đặt `-1` nếu không gắn còi) |

- **Thoát về Menu từ bất kỳ game nào:** Nhấn giữ đồng thời **`BTN0 + BTN1` trong `1 giây`**.

---

## 3. Kiến trúc FreeRTOS

| Task | Priority | Stack | Vai trò |
|---|---|---|---|
| `Tmr Svc` (kernel) | `6` | `2048 B` | Xử lý lệnh timer ngay lập tức, gắn `token` thế hệ cho các timer sự kiện. |
| `button_task` | `5` | `3072 B` | Nhận bit thông báo từ `button_isr_handler`, phân loại nút và theo dõi giữ `BTN0+BTN1`. |
| `GAME_task` | `4` | `4096 B` | Điều phối thuần event-driven qua 1 queue duy nhất `g_app_evt_queue` (`24 × app_evt_t`) cho Menu và toàn bộ game. |
| `task_bullet` | `4` | `3072 B` | Xử lý đạn & ăn điểm/tiền cho Brick Shooter qua binary semaphore `g_shooter_bullet_sem`. |
| `task_quiz` | `4` | `3072 B` | Sinh sóng gạch & kiểm tra Game Over cho Brick Shooter qua binary semaphore `g_shooter_wave_sem`. |
| `LCD_task` | `3` | `4096 B` | Gatekeeper sở hữu độc quyền I2C LCD; thức dậy bằng Task Notification, copy `g_app` dưới `g_game_mutex` (timeout `200 ms`) rồi ghi LCD theo cơ chế dirty-diff. |
| `sound_task` | `2` | `2560 B` | Đọc `s_sfx_queue` (`8 × sfx_id_t`) và phát âm thanh PWM LEDC không làm chậm `GAME_task`. |
| `storage_task` | `2` | `3072 B` | Gom thay đổi Ví tiền (`500 ms` debounce) rồi ghi xuống NVS Flash an toàn với `CONFIG_FREERTOS_IN_IRAM=y`. |

---

## 4. Hướng dẫn Build & Nạp Firmware (ESP-IDF v6.0.2)

```powershell
$env:IDF_PYTHON_ENV_PATH = 'C:\Espressif\tools\python\v6.0.2\venv'
. C:\esp\v6.0.2\esp-idf\export.ps1
idf.py set-target esp32c3
idf.py build
idf.py -p COMx flash monitor
```
