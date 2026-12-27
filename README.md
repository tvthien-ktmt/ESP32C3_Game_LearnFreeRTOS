# ESP32-C3 Game Console (ESP-IDF v6.0.2 + FreeRTOS + LCD1602 I2C + Buzzer + NVS)

Hệ thống máy chơi game cầm tay **9 trò chơi** + **Shop / Settings / Stats** viết bằng ngôn ngữ **C** trên nền tảng **ESP-IDF v6.0.2** và **FreeRTOS** cho vi điều khiển **ESP32-C3**, sử dụng màn hình **LCD 16x2 giao tiếp I2C (PCF8574 @ 100 kHz)**, **3 nút nhấn vật lý** (ngắt mức thấp + bộ lọc chống dội 20 ms), **còi Buzzer thụ động (PWM LEDC)**, **Quản lý năng lượng (Light Sleep + Deep Sleep)** và **lưu NVS dạng blob có phiên bản**.

---

## 1. Cấu trúc thư mục & File mã nguồn

| Đường dẫn | Vai trò chi tiết |
|---|---|
| `CMakeLists.txt` | File cấu hình gốc CMake của ESP-IDF (`project(esp32c3_game_console)`). |
| `sdkconfig.defaults` | Target `esp32c3`, `CONFIG_FREERTOS_HZ=1000`, `CONFIG_PM_ENABLE=y`, `CONFIG_FREERTOS_USE_TICKLESS_IDLE=y`, Trace/Runtime stats, TWDT 10s. |
| `main/Kconfig.projbuild` | Cấu hình chân I2C, địa chỉ LCD, 3 nút nhấn (giới hạn `GPIO0..5` để đánh thức deep sleep), timeout RPS, chân Buzzer, bật/tắt Power Save. |
| `main/app_core.h` / `main/app_state.h` | Kiểu dữ liệu cốt lõi, `game_ops_t`, `lcd_frame_t`, `console_save_t`, `union` trạng thái dùng chung duy nhất bởi `GAME_task`. |
| `main/main.c` | Khởi tạo NVS/PM/RTOS cấp phát tĩnh (`xTaskCreateStatic`/`xQueueCreateStatic`), `button_task` (quét 5 ms), `GAME_task` (chủ sở hữu duy nhất + TWDT), `LCD_task` (khôi phục lỗi I2C + glyph động), `storage_task` (NVS blob có flush). |
| `main/app_screens.c` | **10.SHOP** (Khiên, Mạng phụ, Skin Pro), **11.SETTINGS** (Âm thanh, Đèn nền, Độ khó, Nhạc nền, Reset NVS), **12.STATS & RTOS** (High score, `vTaskList`, `vTaskGetRunTimeStats`). |
| `main/game_sound.c` | `sound_task` với hàng đợi ưu tiên độ dài 1 (`xQueueOverwrite`), ngắt âm tức thì, hỗ trợ tắt tiếng và giữ `ESP_PM_NO_LIGHT_SLEEP` khi phát còi. |
| `main/game_*.c` / `main/game_*.h` | 9 module game độc lập triển khai `game_ops_t` (RPS, Memory, Shooter, Dino, Mole, Rush, Rhythm, Flappy, Slots). |
| `components/clcd_i2c/` | Driver LCD 16x2 PCF8574 (`100 kHz`), khởi tạo HD44780 4-bit chuẩn datasheet, mọi hàm ghi trả về `esp_err_t`. |
| `components/game_symbols/` | Bộ glyph CGRAM 5x8 và skin nhân vật cho từng màn hình/game. |
| `components/game_logic/` | Luật chơi, tính điểm/payout, format tiền/HUD, ghép glyph OR bằng C thuần (không phụ thuộc FreeRTOS/ESP-IDF). |
| `tests/host_test.c` | Unit test chạy trực tiếp trên PC bằng `gcc` và GitHub Actions CI (`.github/workflows/ci.yml`). |

---

## 2. Sơ đồ đấu dây mặc định (`idf.py menuconfig`)

| Thiết bị | Chân trên module | Chân ESP32-C3 | Cấu hình Kconfig | Ghi chú |
|---|---|---|---|---|
| LCD I2C | `GND` / `VCC` | `GND` / `5V` | — | Chỉnh biến trở tương phản sau module |
| LCD I2C | `SDA` | `GPIO4` | `CONFIG_GAME_I2C_SDA_GPIO` | Tốc độ `100 kHz` (xem lưu ý mức điện áp 5V bên dưới) |
| LCD I2C | `SCL` | `GPIO5` | `CONFIG_GAME_I2C_SCL_GPIO` | Tự dò `0x27` / `0x3F` |
| Nút 0 (`BTN0`) | Thường hở xuống `GND` | `GPIO0` | `CONFIG_GAME_BTN_0_GPIO` | `GPIO_INTR_LOW_LEVEL`, hỗ trợ deep sleep (`GPIO0..5`) |
| Nút 1 (`BTN1`) | Thường hở xuống `GND` | `GPIO1` | `CONFIG_GAME_BTN_1_GPIO` | `GPIO_INTR_LOW_LEVEL`, hỗ trợ deep sleep (`GPIO0..5`) |
| Nút 2 (`BTN2`) | Thường hở xuống `GND` | `GPIO3` | `CONFIG_GAME_BTN_2_GPIO` | `GPIO_INTR_LOW_LEVEL`, hỗ trợ deep sleep (`GPIO0..5`) |
| Buzzer thụ động | Chân `+` (chân `-` nối `GND`) | `GPIO6` | `CONFIG_GAME_BUZZER_GPIO` | PWM LEDC (đặt `-1` nếu không gắn còi) |

- **Tạm dừng / Thoát về Menu:** Nhấn đồng thời **`BTN0 + BTN1`** để **Pause / mở xác nhận thoát** ngay lập tức; giữ đủ **`1 giây`** để thoát thẳng về Menu.

> **Lưu ý phần cứng I2C (quan trọng):** ESP32-C3 không chịu được mức 5V (mức vào tối đa khoảng `VDD + 0.3V`). Nhiều module LCD I2C PCF8574 có sẵn điện trở kéo lên `VCC` (5V), sẽ kéo `SDA`/`SCL` lên 5V. Hãy cấp nguồn khi chưa truyền dữ liệu và đo điện áp `SDA`, `SCL` so với `GND`. Nếu lớn hơn `3.6V`:
> 1. Dùng mạch chuyển mức logic I2C 2 kênh (ví dụ BSS138) — **khuyên dùng**.
> 2. Hoặc tháo điện trở kéo lên trên module PCF8574 và gắn 2 điện trở `4.7 kΩ` kéo lên `3V3` (lưu ý: theo datasheet PCF8574 chạy 5V cần `VIH >= 0.7×VCC = 3.5V`, nên `3.3V` là ngoài spec dù thường vẫn chạy).
> 3. Hoặc cấp `VCC` LCD bằng `3V3` nếu module hiển thị đủ rõ. Ngoài ra, pull-up nội của ESP32-C3 (~45 kΩ) quá yếu cho I2C, cần có pull-up ngoài phù hợp.
>
> **Lưu ý chạy pin & tiêu thụ điện:** Đèn LED nguồn, LDO trên dev board và LCD 5V tiêu thụ dòng nền đáng kể ngay cả khi ESP32-C3 ngủ sâu. Để chạy pin lâu dài, nên ngắt nguồn LCD bằng MOSFET, dùng cell Li-Po có mạch bảo vệ + boost 5V cho LCD (và cầu phân áp ADC nếu muốn đo pin).

---

## 3. Kiến trúc FreeRTOS (Single-Owner, Không Mutex)

```text
 ISR ─> button_task ─┐
                     ├─> s_app_evt_queue ─> GAME_task (chủ sở hữu duy nhất g_app + TWDT)
 software timers ────┘                         ├─> s_frame_queue (1)  ─> LCD_task (I2C + CGRAM động)
                                               ├─> s_sfx_queue (1)    ─> sound_task (LEDC + PM lock)
                                               └─> s_storage_queue(1) ─> storage_task (NVS blob)
```

| Task | Priority | Stack (Static) | Vai trò |
|---|---|---|---|
| `Tmr Svc` (kernel) | `6` | `2048 B` | Đẩy sự kiện timer kèm `token` thế hệ vào `s_app_evt_queue`. |
| `button_task` | `5` | `2560 B` | Quét nút mỗi `5 ms`, ổn định `20 ms`, phát hiện nhấn giữ `BTN0+BTN1`. |
| `GAME_task` | `4` | `4096 B` | Chủ sở hữu duy nhất `g_app`, điều phối qua bảng `game_ops_t`, quản lý Pause, khóa input kết thúc màn `800 ms`, idle sleep. |
| `LCD_task` | `3` | `4096 B` | Gatekeeper sở hữu độc quyền I2C LCD; dirty-diff an toàn lỗi, nạp glyph ghép động, tự reset bus & khôi phục LCD khi lỗi I2C. |
| `sound_task` | `2` | `2560 B` | Phát SFX theo mức ưu tiên (`xQueueOverwrite`) & nhạc nền menu có thể ngắt tức thì. |
| `storage_task` | `2` | `3072 B` | Gom thay đổi (`500 ms` debounce) ghi `save_v1` xuống NVS Flash và hỗ trợ flush đồng bộ trước khi deep sleep. |

---

## 4. Quản lý năng lượng

- **Tắt đèn nền khi rảnh (`30 giây`):** Ở Menu hoặc màn chờ, tự tắt đèn nền LCD; lần bấm phím đầu tiên chỉ bật lại đèn nền và không kích hoạt thao tác ngoài ý muốn.
- **Light Sleep tự động:** Bật `CONFIG_PM_ENABLE` (`80/10 MHz` DFS) + `CONFIG_FREERTOS_USE_TICKLESS_IDLE` + `gpio_wakeup_enable`. Buzzer giữ lock `ESP_PM_NO_LIGHT_SLEEP` trong lúc phát âm. Có tùy chọn `CONFIG_GAME_ENABLE_POWER_SAVE` trong `menuconfig` để tắt khi debug qua USB-Serial-JTAG.
- **Deep Sleep (`5 phút` rảnh, hoặc `15 phút` khi đang Pause):** Lưu NVS đồng bộ, tắt đèn nền và màn hình LCD, đợi nhả hết nút (tối đa `10 s`), gọi `esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown` cho các nút không bị kẹt trong `GPIO0/1/3` (ESP-IDF v6.0 API) rồi vào `esp_deep_sleep_start()`. Nếu cả 3 nút đều kẹt thấp, máy fallback sang timer wakeup `60 s` và ngủ tiếp ngay đầu `app_main()` nếu nút chưa nhả.

---

## 5. Build, Test trên PC & Nạp Firmware

### Chạy Unit Test thuần C trên PC
```powershell
gcc -std=c11 -Wall -Wextra -Wshadow -Wswitch-enum -Werror -Icomponents/game_logic/include components/game_logic/game_logic.c tests/host_test.c -o host_test.exe
.\host_test.exe
```

### Build & Nạp Firmware ESP32-C3 (ESP-IDF v6.0.2)
```powershell
$env:IDF_PYTHON_ENV_PATH = 'C:\Espressif\tools\python\v6.0.2\venv'
. C:\esp\v6.0.2\esp-idf\export.ps1
idf.py set-target esp32c3
idf.py build
idf.py -p COMx flash monitor
```
