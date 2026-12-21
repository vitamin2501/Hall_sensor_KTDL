# Máy đo từ trường SS495A (STM32F411 - KTDL)

Dự án đo từ trường sử dụng vi điều khiển **STM32F411** kết hợp cảm biến Hall **SS495A**, hiển thị kết quả lên màn hình **OLED SSD1306 (I2C)** và xuất dữ liệu CSV về máy tính qua **UART**.

---

## 1. Sơ đồ nối chân (Pinout)

### Cảm biến & Nguồn (`ADC1`)
| Chân STM32 | Chức năng | Ghi chú |
|---|---|---|
| `PA6` (`ADC1_IN6`) | Tín hiệu ra của SS495A (`Vout`) | Qua mạch đệm/hạ áp MCP6002 (`R2 = 10kΩ`, `R3 = 20kΩ`) + lọc RC `1kΩ / 100nF` |
| `PA7` (`ADC1_IN7`) | Đo điện áp nguồn 5V (`Vs`) cấp cho cảm biến | **Không nối thẳng 5V vào `PA7`** — phải qua cầu phân áp `10kΩ / 20kΩ` |

#### Chi tiết cách nối mạch vào `PA6` và `PA7`

1. **Đo nguồn 5V (`Vs` $\rightarrow$ `PA7`):**
   Chân `PA7` chỉ chịu được tối đa `3.3V` (`~3.6V` max), nên **tuyệt đối không nối trực tiếp `Vs (5V)` vào `PA7`**. Hãy mắc cầu phân áp như sau:
   ```text
   Vs (nguồn 5V cấp cho SS495A & MCP6002)
     │
    [R5 = 10 kΩ]
     │
     ├──────────────► PA7 (STM32 ADC1_IN7)   (nên gắn thêm tụ 100nF xuống GND nếu có)
     │
    [R6 = 20 kΩ]
     │
    GND (chung với GND của STM32)
   ```
   - **Một đầu `R5 (10 kΩ)`** nối vào đường **`Vs` (5V)**.
   - **Điểm nối giữa `R5` và `R6`** kéo dây vào chân **`PA7`** của STM32.
   - **Đầu còn lại của `R6 (20 kΩ)`** nối xuống **`GND`**.
   - **Lưu ý nếu nguồn USB hơi cao (`> 4.95 V`):** Với cặp `10k / 20k`, $V_{\text{PA7}} = \frac{2}{3} V_s$, nên khi $V_s \ge 5.0\text{ V}$ thì `PA7` chạm trần `3.3 V` (vẫn an toàn cho chip nhưng OLED sẽ báo `Vs:CLIP`). Nếu muốn đo `Vs` tới `5.5 V` không bị `CLIP`, đổi riêng cặp trở ở `PA7` thành `R5 = 10 kΩ`, `R6 = 15 kΩ` rồi sửa `VS_R3_OHM` trong [Core/Inc/hall_sensor.h](Core/Inc/hall_sensor.h) thành `15000.0f`.

2. **Đo tín hiệu cảm biến (`SS495A` $\rightarrow$ `MCP6002` $\rightarrow$ `PA6`):**
   ```text
   Ngõ ra U2:B (chân 7 MCP6002) ────[ R4 = 1 kΩ ]────┬────► PA6 (STM32 ADC1_IN6)
                                                     │
                                                 [C3 = 100 nF]
                                                     │
                                                    GND
   ```

### Màn hình OLED SSD1306 (`I2C1`, địa chỉ `0x3C`)
| Chân STM32 | Chân OLED |
|---|---|
| `PB6` (`I2C1_SCL`) | `SCL` |
| `PB7` (`I2C1_SDA`) | `SDA` |
| `3.3V` / `GND` | `VCC` / `GND` |

### Module USB-UART (`USART1` — tùy chọn để log CSV & điều khiển)
| Chân STM32 | Chân USB-UART | Ghi chú |
|---|---|---|
| `PA9` (`USART1_TX`) | `RX` (`RXD`) | Nối chéo TX $\rightarrow$ RX |
| `PA10` (`USART1_RX`) | `TX` (`TXD`) | Nối chéo RX $\leftarrow$ TX |
| `GND` | `GND` | Bắt buộc nối chung mass |

> **Lưu ý khi cắm USB-UART:**
> - **Không nối dây `3.3V`/`5V`** từ USB-UART sang STM32 nếu board STM32 đang được cấp nguồn riêng.
> - Gạt jumper mức logic trên USB-UART về **`3.3V`**.

---

## 2. Quy trình thao tác khi đo

### Bước 1: Chuẩn bị & Cấp nguồn
1. Đặt cảm biến SS495A ở nơi **không có từ trường ngoài** (tránh xa nam châm, loa, nguồn xung...).
2. Cấp nguồn cho mạch STM32.
3. *(Nếu dùng máy tính thu dữ liệu)* Cắm USB-UART và mở phần mềm Serial Terminal (PuTTY, Tera Term, Hercules...) với cấu hình:
   - **Baud rate:** `115200`
   - **Data:** `8 bit` | **Parity:** `None` | **Stop:** `1 bit`

### Bước 2: Chờ tự động lấy mốc 0 (`AUTO ZERO...`)
- Khi mới bật nguồn, OLED hiện màn hình chào `HALL SS495A` trong **3 giây**, sau đó chuyển sang:
  `AUTO ZERO...` — `Giu B = 0 (khong dua nam cham)`
- Giữ nguyên **không có nam châm** trong khoảng **3 giây** (`47` block × `64 ms` ≈ `3.01 s`) để mạch tự đo điện áp nền và đặt mốc `0`.

### Bước 3: Tiến hành đo
Khi OLED chuyển sang màn hình đo chính:
1. Đưa nam châm hoặc vật cần đo lại gần mặt cảm biến SS495A.
2. Quan sát kết quả trên OLED (cập nhật mỗi `100 ms`):
   - **Góc trên phải:** Cực từ trường (`POLE:S` khi `B > +1 G`, `POLE:N` khi `B < -1 G`, `POLE:0` khi gần `0`). Nếu hiện **`SAT!`** nghĩa là từ trường quá mạnh bị bão hòa, cần đưa nam châm ra xa hơn.
   - **Số lớn ở giữa:** Từ trường theo đơn vị **mT**.
   - **Dòng dưới số lớn:** Từ trường theo **Gauss (`G`)** và độ lệch chuẩn nhiễu ngẫu nhiên **`s:...` (`sigma`)**.
   - **Thanh biểu đồ:** Biểu diễn độ lớn và chiều từ trường trong dải `±670 G`.
   - **Dòng dưới cùng:** Điện áp đầu ra cảm biến `Vo` và điện áp nguồn cảm biến `Vs` (`Vs:CLIP` nếu `PA7` bị bão hòa/lỗi và mạch tạm dùng giá trị danh định `5.0 V`).
3. Trên máy tính (nếu nối UART): Mỗi `200 ms` hệ thống gửi 1 dòng CSV theo định dạng:
   `ms,raw_pa6,raw_pa7,raw_vref,Vdda,Vs,Vout,B_G,B_mT,sigma_G,sat,vs_clip,rej`

### Bước 4: Tạm dừng / Tiếp tục đo & Đặt lại mốc 0
- **Dừng đo (HOLD) / Tiếp tục đo:** Gửi ký tự **`s`** (`S`) hoặc **`p`** (`P`) từ phần mềm Serial trên máy tính để bật/tắt chế độ tạm dừng (hoặc gửi **`r`** / **`R`** để tiếp tục đo). Khi dừng, `TIM2` ngừng kích ADC, OLED giữ nguyên giá trị cuối và hiện nhãn **`HOLD`** ở góc trên phải, Serial ngừng xuất CSV và báo `# PAUSED` (khi chạy lại báo `# RESUMED`).
- **Đặt lại mốc 0 (Re-zero):** Nếu đổi vị trí/hướng cảm biến làm giá trị nền bị lệch khỏi `0`:
  1. Đưa nam châm ra xa.
  2. Gửi ký tự **`z`** hoặc **`Z`** từ phần mềm Serial trên máy tính (hoặc nhấn nút **Reset** trên mạch).
  3. Chờ **3 giây** để mạch chạy lại `AUTO ZERO...` (trên Serial sẽ in `# ZEROED`), sau đó tiếp tục đo.

---

## 3. Hướng dẫn sử dụng Tera Term để xem và lưu dữ liệu

1. **Cắm USB-UART vào máy tính** (đã nối dây với `PA9`/`PA10`/`GND` theo mục 1).
2. **Mở Tera Term** $\rightarrow$ chọn **Serial** $\rightarrow$ chọn đúng cổng **COM** của USB-UART (có thể kiểm tra trong *Device Manager $\rightarrow$ Ports (COM & LPT)*) $\rightarrow$ nhấn **OK**.
3. **Cài đặt thông số UART:**
   - Vào menu **Setup $\rightarrow$ Serial port...**
   - Chỉnh:
     - **Speed (Baud rate):** `115200`
     - **Data:** `8 bit`
     - **Parity:** `none`
     - **Stop bits:** `1 bit`
     - **Flow control:** `none`
   - Nhấn **New setting**.
4. **Xem số liệu & Điều khiển từ bàn phím:**
   - Nhấn nút **Reset** trên mạch STM32 (hoặc mới cấp nguồn), màn hình Tera Term sẽ in dòng tiêu đề CSV và cập nhật số đo mỗi `200 ms`.
   - Gõ **`s`** / **`p`** để **dừng đo (`HOLD`)** hoặc **đo tiếp** (hoặc gõ **`r`** để tiếp tục đo).
   - Khi muốn đặt lại mốc `0` (lúc không có nam châm), bấm chuột vào cửa sổ Tera Term rồi gõ phím **`z`** hoặc **`Z`**. Mạch sẽ báo `# ZEROED` và tự động lấy lại mốc `0`.
5. **Lưu dữ liệu thành file `.csv` (để mở bằng Excel / Python):**
   - Trước hoặc trong khi đo, vào menu **File $\rightarrow$ Log...**
   - Đặt tên file kết thúc bằng **`.csv`** (ví dụ `do_tu_truong.csv`), chọn nơi lưu $\rightarrow$ nhấn **Save**.
   - Khi đo xong, mở cửa sổ **Tera Term: Log** nhỏ đang chạy nền $\rightarrow$ nhấn **Close** để kết thúc ghi file.

---

## 4. Cấu trúc code chính

- [Core/Src/main.c](Core/Src/main.c): Khởi tạo ngoại vi, vòng lặp chính (`while(1)`) điều phối đo, cập nhật OLED (`100 ms`), gửi CSV qua UART (`200 ms`) và nhận lệnh `z`/`Z`.
- [Core/Inc/hall_sensor.h](Core/Inc/hall_sensor.h) & [Core/Src/hall_sensor.c](Core/Src/hall_sensor.c): Thu thập mẫu `ADC1 + DMA2_Stream0` kích bằng `TIM2` (`1 kHz`, `64` mẫu/block), bù `VREFINT`, bù nguồn `Vs`, lọc nhiễu `3-sigma`, tự động lấy mốc `0` và tính `B` (Gauss / mT).
- [Core/Inc/ui_oled.h](Core/Inc/ui_oled.h) & [Core/Src/ui_oled.c](Core/Src/ui_oled.c): Hiển thị giao diện lên màn hình OLED SSD1306 (`128x64`).
- [Core/Inc/ssd1306_conf.h](Core/Inc/ssd1306_conf.h): File cấu hình cho thư viện SSD1306 (chọn `STM32F4`, `I2C`, `hi2c1`, địa chỉ `0x3C`, và các font chữ).
