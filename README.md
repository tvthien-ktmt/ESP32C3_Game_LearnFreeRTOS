# ESP32-C3 Game Console (ESP-IDF v6.0.2 + FreeRTOS + LCD1602 I2C)

Hệ thống máy chơi game đa trò chơi viết bằng ngôn ngữ **C** trên nền tảng **ESP-IDF v6.0.2** và **FreeRTOS** cho vi điều khiển **ESP32-C3**, sử dụng màn hình **LCD 16x2 giao tiếp I2C (PCF8574)** và **3 nút nhấn vật lý** dùng ngắt ngoài (GPIO ISR).

---

## 1. Cấu trúc thư mục & File mã nguồn

| Đường dẫn | Vai trò chi tiết |
|---|---|
| `CMakeLists.txt` | File cấu hình gốc CMake của ESP-IDF (`project(esp32c3_game_console)`). |
| `sdkconfig.defaults` | Cấu hình mặc định target `esp32c3`, `CONFIG_FREERTOS_HZ=1000`, bật FreeRTOS Software Timers (`CONFIG_FREERTOS_USE_TIMERS=y`). |
| `main/CMakeLists.txt` | Đăng ký component `main` gồm 4 file `.c` và liên kết `clcd_i2c`, `game_symbols`, `esp_driver_gpio`, `esp_driver_i2c`, `freertos`, `esp_hw_support`, `log`. |
| `main/Kconfig.projbuild` | Menu cấu hình trong `idf.py menuconfig` (`ESP32-C3 Game Console Configuration`): chọn chân I2C, địa chỉ LCD, chân 3 nút nhấn, thời gian timeout game Kéo-Búa-Bao. |
| `main/game_manager.h` | Khai báo toàn bộ enum trạng thái, struct dữ liệu của 3 game, handle FreeRTOS dùng chung (`g_game_mutex`, semaphores, queues, timers) và API giữa các module. |
| `main/main.c` | Khởi tạo toàn bộ RTOS objects (`app_main`), xử lý ngắt GPIO (`button_isr_handler`), `button_task`, `Button_callback_function`, Menu chọn game, điều phối sự kiện `GAME_task` (QueueSet) và tác vụ hiển thị `LCD_task`. |
| `main/game_rps.c` | Toàn bộ logic & hiển thị **Game 1: Rock - Paper - Scissors (Kéo - Búa - Bao)** theo `T6.xlsx`. |
| `main/game_memory.c` | Toàn bộ logic & hiển thị **Game 2: Memory Sequence (Nhớ Ký Tự)** theo `T2.xlsx`. |
| `main/game_shooter.c` | Toàn bộ logic, `task_bullet`, `task_quiz` & hiển thị **Game 3: Brick Shooter (Bắn Gạch / Đua Xe 4 làn)** chuyển từ bài `buoi_12`. |
| `components/clcd_i2c/CLCD_I2C.c` & `include/CLCD_I2C.h` | Thư viện LCD 16x2 PCF8574 port từ STM32 HAL sang ESP-IDF `driver/i2c_master.h` (hỗ trợ cả địa chỉ 7-bit `0x27`/`0x3F` và 8-bit `0x4E`). |
| `components/game_symbols/game_symbols.c` & `include/game_symbols.h` | Thư viện thiết kế & nạp ký hiệu 5x8 vào CGRAM LCD riêng cho Menu và từng game, cùng các hàm xử lý/đánh giá ký hiệu. |

---

## 2. Yêu cầu phần cứng & Sơ đồ đấu dây

### Linh kiện
1. **Board ESP32-C3** (ESP32-C3 SuperMini, DevKitM-1, Zero, ...).
2. **Màn hình LCD 1602 (16x2) gắn module I2C PCF8574** (hỗ trợ tự dò địa chỉ `0x27` và `0x3F`).
3. **3 nút nhấn thường hở (NO)** nối xuống `GND` (không cần trở kéo ngoài vì phần mềm đã bật `GPIO_PULLUP_ENABLE`).

### Bảng nối chân mặc định (có thể chỉnh trong `idf.py menuconfig`)
| Thiết bị | Chân trên module | Chân ESP32-C3 | Cấu hình Kconfig | Ghi chú |
|---|---|---|---|---|
| LCD I2C | `GND` | `GND` | — | Chung mass |
| LCD I2C | `VCC` | `5V` (`VBUS`) | — | Chỉnh biến trở tương phản sau module nếu chưa thấy chữ |
| LCD I2C | `SDA` | `GPIO4` | `CONFIG_GAME_I2C_SDA_GPIO` | Internal pull-up bật, tốc độ `100 kHz` |
| LCD I2C | `SCL` | `GPIO5` | `CONFIG_GAME_I2C_SCL_GPIO` | Địa chỉ mặc định `0x27` (tự fallback `0x3F`) |
| Nút 0 (`BTN0`) | 1 chân nút, chân kia `GND` | `GPIO0` | `CONFIG_GAME_BTN_0_GPIO` | Ngắt cạnh xuống `GPIO_INTR_NEGEDGE` |
| Nút 1 (`BTN1`) | 1 chân nút, chân kia `GND` | `GPIO1` | `CONFIG_GAME_BTN_1_GPIO` | Ngắt cạnh xuống `GPIO_INTR_NEGEDGE` |
| Nút 2 (`BTN2`) | 1 chân nút, chân kia `GND` | `GPIO3` | `CONFIG_GAME_BTN_2_GPIO` | Ngắt cạnh xuống `GPIO_INTR_NEGEDGE` |

---

## 3. Kiến trúc FreeRTOS & Cơ chế chống lỗi

### 3.1. Danh sách Tasks & Mức ưu tiên (Priorities)
| Task | Priority | Stack | Vai trò |
|---|---|---|---|
| `button_task` | `5` (cao nhất) | `2560 B` | Chờ `xTaskNotifyWait` từ GPIO ISR, gọi `Button_callback_function()` phân loại nút, theo dõi nhấn giữ `BTN0 + BTN1` trong `1s` để thoát về Menu. |
| `GAME_task` | `4` | `3072 B` | Chờ đồng thời 2 hàng đợi qua `QueueSet` (`s_game_qset`): nhận input người dùng từ `g_user_choice_queue` và sự kiện timeout/chuyển pha từ `s_timer_evt_queue`; điều phối logic Menu & từng game. |
| `task_bullet` | `4` | `2560 B` | Chạy riêng cho Game 3 (Brick Shooter): chờ `g_shooter_bullet_sem` (150 ms/nhịp) để dịch đạn, xóa cột đầy gạch, tăng điểm/level. Ngủ `0%` CPU khi ở game khác. |
| `task_quiz` | `4` | `2560 B` | Chạy riêng cho Game 3 (Brick Shooter): chờ `g_shooter_wave_sem` để sinh cột gạch mới và dịch sóng gạch về bên trái, kiểm tra chạm cột 1 (Game Over). Ngủ `0%` CPU khi ở game khác. |
| `LCD_task` | `3` | `3072 B` | Khởi tạo I2C bus + LCD, nạp CGRAM theo game hiện tại, chờ Binary Semaphore `g_lcd_sync_sem`, copy nhanh snapshot trạng thái dưới `g_game_mutex` rồi mới vẽ ra I2C LCD. |

### 3.2. Danh sách Đồng bộ hóa (Mutex, Semaphores, Queues, Timers)
- **Mutex (`g_game_mutex` — `xSemaphoreCreateMutex()`)**:
  - Hỗ trợ **Priority Inheritance** chống *Priority Inversion*.
  - Bảo vệ biến dùng chung `g_app` (`app_state_t`).
  - Mọi thao tác giữ mutex chỉ kéo dài vài microsecond (chỉ copy/cập nhật RAM); **tuyệt đối không** giữ mutex khi truyền I2C LCD, không gọi `vTaskDelay()`, không chờ queue/semaphore khác, và **không có** `return`/`continue`/`break` trong vùng giữ mutex.
- **Binary Semaphore (`g_lcd_sync_sem`)**:
  - Đồng bộ hiển thị: `LCD_task` chỉ thức dậy và vẽ lại màn hình khi trạng thái thực sự thay đổi (không refresh LCD định kỳ mỗi giây).
- **Counting Semaphores**:
  - `g_symbol_gen_sem` (tối đa `10`): Ràng buộc chỉ cho phép sinh **đúng 10 ký hiệu** cho mỗi ván mới / mỗi lần chơi lại trong Game 1 (`game_rps.c`) và Game 2 (`game_memory.c`).
  - `g_shooter_bullet_sem` (tối đa `10`) & `g_shooter_wave_sem` (tối đa `10`): Điều khiển nhịp `task_bullet` và `task_quiz` trong Game 3 (`game_shooter.c`).
- **Queues & QueueSet**:
  - `g_user_choice_queue` (12 phần tử `user_input_msg_t`): Lưu `{notify_id, action}` do `Button_callback_function()` nạp vào.
  - `s_timer_evt_queue` (12 phần tử `timer_evt_t`): Nhận thông báo non-blocking (`timeout = 0`) từ Timer callback (tránh block hoặc lấy mutex trong `Tmr Svc`).
  - `s_game_qset` (`xQueueCreateSet(24)`): Gộp `g_user_choice_queue` + `s_timer_evt_queue` để `GAME_task` xử lý thuần event-driven; rút cạn queue an toàn qua `app_drain_event_queues()` bằng `xQueueSelectFromSet(..., 0)` (không gọi `xQueueReset` lên queue nằm trong `QueueSet`).
  - `g_rps_comp_queue` (10 phần tử `rps_choice_t`): Hàng đợi lưu chuỗi 10 lựa chọn bí mật của máy trong Game 1.
  - `g_mem_seq_queue` (10 phần tử `mem_symbol_t`): Hàng đợi lưu chuỗi ký hiệu của màn chơi trong Game 2.
- **Software Timers**:
  - `g_input_timeout_timer` (**one-shot / non-autoreload `pdFALSE`**): Đếm quá giờ nhập của người chơi trong Game 1 & Game 2; chỉ kích 1 lần khi hết hạn để báo thua (`TIME OUT!`), không gây refresh LCD thừa.
  - `g_phase_timer` (**one-shot / non-autoreload `pdFALSE`**): Chuyển pha hiển thị -> bôi đen trong Game 2 và tự qua màn sau banner `LEVEL xx CLEAR!` (`1.5s`) ở Game 1 & Game 2 mà không dùng `vTaskDelay` trong `GAME_task`.
  - `g_shooter_bullet_timer` (`150 ms`, `pdTRUE`) & `g_shooter_wave_timer` (`1000 ms` giảm xuống `200 ms` theo level, `pdTRUE`): Cấp nhịp cho Game 3.

---

## 4. Chi tiết toàn bộ chức năng & các trò chơi

### 4.0. Menu chọn game (`GAME_MODE_MENU`)
Khi bật nguồn ESP32-C3 (hoặc thoát từ game ra), màn hình LCD 16x2 hiển thị danh sách 3 trò chơi với con trỏ mũi tên `►` (`MENU_SYM_CURSOR`):
1. `1.ROCK PAPER SCIS` (Kéo - Búa - Bao)
2. `2.MEMORY SYMBOL` (Nhớ Ký Tự)
3. `3.BRICK SHOOTER` (Bắn Gạch 4 làn)

**Điều khiển trên Menu & Thoát game**:
- `BTN0` (`GPIO0`): Di chuyển con trỏ lên.
- `BTN1` (`GPIO1`): Di chuyển con trỏ xuống.
- `BTN2` (`GPIO3`): Vào trò chơi đang chọn.
- **Nhấn giữ đồng thời `BTN0 + BTN1` trong `1 giây`** ở bất kỳ màn hình nào: Dừng game hiện tại, tắt toàn bộ timer game và quay về Menu chọn game.

---

### 4.1. Game 1: Rock - Paper - Scissors (`main/game_rps.c` — theo `T6.xlsx`)
- **Mô tả**: Máy tính tạo một chuỗi 10 quyết định (Kéo / Búa / Bao) được che kín trên LCD (`0xFF`). Người chơi lần lượt chọn 10 nước đi; sau 10 lượt nếu số trận thắng `>=` số trận thua thì thắng màn và tăng Level; ngược lại thua và chơi lại chính Level đó.
- **Ký hiệu CGRAM & CGROM**:
  - Slot `1` (`RPS_SYM_SCISSORS`): Biểu tượng **Kéo** (`GLYPH_RPS_SCISSORS`).
  - Slot `2` (`RPS_SYM_ROCK`): Biểu tượng **Búa** (`GLYPH_RPS_ROCK`).
  - Slot `3` (`RPS_SYM_PAPER`): Biểu tượng **Bao** (`GLYPH_RPS_PAPER`).
  - Slot `4` (`RPS_SYM_LEVEL`): Mũi tên level `►` (`GLYPH_PLAY_ARROW`).
  - CGROM: `0xFF` (ô đen che lựa chọn máy), `0x7E` (`->` chỉ nước đi vừa chọn), `'$'` (biểu tượng điểm).
- **Mã ngắt Notify & Nút nhấn**:
  - `BTN0` (`GPIO0`) -> gửi notify `0x0001` -> **Kéo** (`RPS_SCISSORS`).
  - `BTN1` (`GPIO1`) -> gửi notify `0x0008` -> **Búa** (`RPS_ROCK`).
  - `BTN2` (`GPIO3`) -> gửi notify `0x0040` -> **Bao** (`RPS_PAPER`).
- **Luồng hoạt động & Luật chơi**:
  1. Màn hình chờ `ROCK PAPER SCIS.` / `PRESS ANY BUTTON`: bấm nút bất kỳ để vào Level 1.
  2. Mỗi ván nạp đúng 10 token vào `g_symbol_gen_sem` -> sinh ngẫu nhiên 10 lựa chọn của máy vào `g_rps_comp_queue` và che bằng 10 khối `0xFF` ở cột `0..9` hàng 0.
  3. Timer one-shot `g_input_timeout_timer` chạy cho mỗi lượt nhập (mặc định `15s` ở Level 1, giảm 1s mỗi Level tới tối thiểu `5s`, chỉnh qua `CONFIG_GAME_RPS_TIMEOUT_SEC`).
  4. Mỗi khi người chơi bấm nút: reset timer lượt kế tiếp, pop lựa chọn máy từ `g_rps_comp_queue` để chấm (`WIN` / `LOSE` / `DRAW`):
     - Hàng 0 cột `0..9`: Mở dần biểu tượng của máy ở các lượt đã đánh.
     - Hàng 1 cột `0..9`: Hiện biểu tượng nước thắng của người chơi tại các lượt `WIN`, kèm `-> <lựa chọn vừa nhấn>` ngay sau vị trí lượt hiện tại.
     - Cột `12..15`: Hàng 0 hiện `► LV` (2 chữ số), Hàng 1 hiện `$ SCORE` (2 chữ số).
  5. Hết 10 lượt:
     - Nếu `win_count >= lose_count`: Hiện `LEVEL xx CLEAR!` + `W:.. L:.. $:..` trong `1.5s` rồi tự sang `level + 1`.
     - Nếu `win_count < lose_count` hoặc hết giờ (`TIME OUT!`): Chuyển `RPS_STATE_LOSE`, hiện `ANY KEY -> RETRY` — nhấn nút bất kỳ để chơi lại Level hiện tại.

---

### 4.2. Game 2: Memory Sequence (`main/game_memory.c` — theo `T2.xlsx`)
- **Mô tả**: Hiện một dãy ký hiệu gồm 3 loại (**Vuông**, **Tam giác**, **Ký tự X**) với độ dài tăng dần theo Level, sau đó bôi đen (`0xFF`). Người chơi phải nhớ và bấm lại đúng thứ tự dãy ký hiệu trong thời gian giới hạn của từng Level.
- **Ký hiệu CGRAM & CGROM**:
  - Slot `1` (`MEM_CGRAM_SQUARE`): Hình **Vuông** (`GLYPH_MEM_SQUARE`).
  - Slot `2` (`MEM_CGRAM_TRIANGLE`): Hình **Tam giác** (`GLYPH_MEM_TRIANGLE`).
  - Slot `3` (`MEM_CGRAM_CROSS`): Hình **Ký tự X** (`GLYPH_MEM_CROSS`).
  - Slot `4` (`MEM_CGRAM_CURSOR`): Con trỏ `►` (`GLYPH_PLAY_ARROW`).
  - CGROM: `0xFF` (ô đen che dãy ký hiệu sau pha ghi nhớ).
- **Mã ngắt Notify & Nút nhấn**:
  - `BTN0` (`GPIO0`) -> gửi notify `0x0001` -> **Vuông** (`MEM_SYM_SQUARE`).
  - `BTN1` (`GPIO1`) -> gửi notify `0x0010` -> **Tam giác** (`MEM_SYM_TRIANGLE`).
  - `BTN2` (`GPIO3`) -> gửi notify `0x0100` -> **Ký tự X** (`MEM_SYM_CROSS`).
- **Độ dài chuỗi & Thời gian giới hạn theo Level**:
  - Counting Semaphore `g_symbol_gen_sem` luôn cấp phép sinh đúng 10 ký hiệu/round; độ dài dãy cần nhớ là `min(level + 2, 10)` (Level 1 = 3 ký tự ... Level 8–10 = 10 ký tự) nạp vào `g_mem_seq_queue`.
  - Thời gian hiện dãy để ghi nhớ (`MEMORIZE!`): `1500 ms + seq_len * 350 ms` (qua `g_phase_timer` one-shot). Mọi thao tác bấm nhầm trong lúc đang hiện hình đều được xả bỏ khi chuyển sang pha nhập.
  - Giới hạn thời gian nhập toàn bộ dãy (qua `g_input_timeout_timer` one-shot):
    - **Level 1 – 4**: tối đa **`4 giây`**
    - **Level 5 – 7**: tối đa **`7 giây`**
    - **Level 8 – 10**: tối đa **`10 giây`**
- **Luồng hiển thị & Luật thắng/thua**:
  - Pha `MEM_STATE_INPUT`: Hàng 0 che dãy bằng `0xFF` kèm `LVxx` ở cuối; Hàng 1 hiển thị gợi ý `► [Vuông]  [Tam giác]  [X]` và điểm ở cuối. Nhập đúng từng ký tự sẽ mở dần ô tương ứng và cộng điểm.
  - Nhập đúng hết dãy: Hiện `LEVEL xx CLEAR!` `1.5s` rồi tăng Level (vượt Level 10 hiện `ALL 10 LV CLEAR!`, bấm nút bất kỳ để chơi lại từ Level 1).
  - Nhập sai (`WRONG!`) hoặc quá thời gian (`TIME OUT!`): Dừng timer, hiện `ANY KEY -> RETRY` — nhấn nút bất kỳ để chơi lại Level hiện tại.

---

### 4.3. Game 3: Brick Shooter (`main/game_shooter.c` — theo `buoi_12`)
- **Mô tả**: Bản đồ 4 làn ngang x 13 cột (nén 2 làn trên vào hàng 0 LCD, 2 làn dưới vào hàng 1 LCD bằng 8 ký tự CGRAM + `0xDF`/`0xA1`). Người chơi điều khiển xe/pháo ở cột 0 né và bắn đạn lấp đầy các ô trống trên từng cột gạch đang tiến từ phải sang trái. Khi cả 4 làn của một cột đều có gạch, cột đó biến mất và cộng điểm.
- **Ký hiệu CGRAM & CGROM**:
  - `0..7` CGRAM: Xe trên (`SHOOTER_CAR_TOP`), Xe dưới (`SHOOTER_CAR_BOT`), Gạch+Gạch (`SHOOTER_BRICK_BRICK`), Gạch+Đạn (`SHOOTER_BRICK_BULLET`), Đạn+Gạch (`SHOOTER_BULLET_BRICK`), Trống+Đạn (`SHOOTER_EMPTY_BULLET`), Đạn+Trống (`SHOOTER_BULLET_EMPTY`), Tường (`SHOOTER_WALL`).
  - CGROM: `0xDF` (gạch nửa trên), `0xA1` (gạch nửa dưới), `0x20` (trống), `0xFF` (vách ngăn cột 13).
- **Điều khiển**:
  - `BTN0` (`GPIO0`): Di chuyển lên làn trên (`lane 3 -> 2 -> 1 -> 0`).
  - `BTN1` (`GPIO1`): Di chuyển xuống làn dưới (`lane 0 -> 1 -> 2 -> 3`).
  - `BTN2` (`GPIO3`): Bắn 1 viên đạn tại cột 1 trên làn hiện tại.
- **Cơ chế tốc độ & Kết thúc**:
  - `task_bullet` (nhịp `150 ms` từ `g_shooter_bullet_sem`): đẩy đạn từ trái sang phải, gắn đạn vào trước gạch, phá cột khi đủ 4/4 ô gạch (`score++`), tính `level = score / 5`.
  - `task_quiz` (nhịp từ `g_shooter_wave_sem`): sinh cột gạch mới ngẫu nhiên (10 mẫu gồm 2 hoặc 3 ô gạch) ở cột 12 và đẩy toàn bộ sóng gạch sang trái. Tốc độ tăng theo level: `1000ms` (Lv0–3) -> `800ms` (Lv4–5) -> `600ms` (Lv6–7) -> `400ms` (Lv8–9) -> `300ms` (Lv10–11) -> `250ms` (Lv12–13) -> `200ms` (Lv14+).
  - Khi bất kỳ gạch nào chạm tới cột `1` ở lượt sóng mới -> `GAME OVER` (`SHOOTER_STATE_END`); bấm nút bất kỳ để chơi lại.

---

## 5. Hướng dẫn Build & Nạp Firmware (ESP-IDF v6.0.2)

```powershell
# 1. Trỏ đúng Python venv của ESP-IDF v6.0.2 (nếu máy có cài nhiều bản IDF)
$env:IDF_PYTHON_ENV_PATH = 'C:\Espressif\tools\python\v6.0.2\venv'

# 2. Kích hoạt môi trường ESP-IDF
. C:\esp\v6.0.2\esp-idf\export.ps1

# 3. (Tùy chọn) Chỉnh chân GPIO / địa chỉ LCD / timeout
idf.py menuconfig

# 4. Chọn target & biên dịch
idf.py set-target esp32c3
idf.py build

# 5. Nạp code & xem Serial Monitor (thay COMx bằng cổng thực tế)
idf.py -p COMx flash monitor
```
