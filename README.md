# Bé Tập Nói – máy học nói cho bé trên M5Stack Tab5

Ứng dụng thẻ hình chạy **không cần mạng** trên M5Stack Tab5 (ESP32-P4):

1. Bé chọn chủ đề (Con vật, Đồ ăn, Đồ vật, Gia đình…) rồi chọn một thẻ.
2. Máy hiện hình to, chữ to và **tự đọc từ đó bằng giọng bố mẹ**.
3. Bé bấm nút micro đỏ **"Bé nói"** và nói theo. Máy tự dừng ghi khi bé nói xong.
4. Máy khen "Giỏi quá!" kèm ngôi sao, rồi **phát lại giọng của bé** để bé tự nghe.
5. Vuốt trái/phải hoặc bấm mũi tên để sang thẻ khác.

Ảnh và giọng nói nằm trên thẻ nhớ microSD, nên bố mẹ tự thêm bài học được.

## Các nút trên màn hình thẻ

| Nút | Bấm | Giữ 2 giây |
|---|---|---|
| 🔊 Nghe (xanh dương) | Nghe giọng mẫu | **Bố mẹ ghi âm giọng mẫu** cho thẻ này (lưu vào thẻ nhớ) |
| 🎤 Bé nói (đỏ) | Bé nói theo (tự dừng sau khi bé im 0,8 giây) | |
| 👂 Nghe lại (xanh lá) | Nghe lại giọng bé vừa nói | |
| Chạm vào hình | Nghe giọng mẫu | |

Ở màn hình chính: nút âm lượng góc phải (Nhỏ / Vừa / To). Giữ chữ **"Bé Tập Nói"** 2 giây để đọc lại thẻ nhớ.
Màn hình tự tối sau 3 phút không ai chạm, chạm vào là sáng lại.

## Bắt đầu nhanh (Windows)

### 1. Chuẩn bị thẻ nhớ
- Thẻ microSD định dạng **FAT32**.
- Giải nén `the_nho_mau/hocnoi.zip` vào thư mục gốc thẻ nhớ, để có `E:\hocnoi\01\...`.
  Bộ mẫu có 37 thẻ trong 4 chủ đề, **chưa có tiếng**: bố mẹ giữ nút "Nghe" 2 giây trên từng thẻ để ghi giọng mình.

### 2. Nạp firmware (không cần cài gì)
1. Cắm Tab5 vào máy tính bằng cáp USB-C (cổng USB-C bên hông).
2. Mở trình duyệt **Chrome hoặc Edge** và vào https://espressif.github.io/esptool-js/
3. Baudrate để `921600`, bấm **Connect**, chọn cổng COM của Tab5.
   Nếu không thấy cổng hoặc không kết nối được: cắm cáp rồi **giữ nút nguồn cho tới khi đèn xanh nháy** rồi thả ra, máy sẽ vào chế độ nạp. Sau đó bấm Connect lại.
4. Ở mục Flash Address nhập `0x0`, chọn file `firmware/be_tap_noi_full.bin`, bấm **Program**.
5. Nạp xong, bấm nút reset (hoặc rút cáp, tắt bật lại). Máy khởi động vào "Bé Tập Nói".

> Lưu ý: nạp firmware này sẽ thay phần mềm mẫu của M5Stack trên Tab5. Muốn quay lại, nạp lại firmware gốc bằng M5Burner.

### 3. Tự làm thẻ học bằng ảnh của gia đình
Cần Python 3 (https://www.python.org) và `pip install pillow`. Muốn dùng file ghi âm điện thoại (.mp3, .m4a) thì cài thêm ffmpeg (`winget install ffmpeg`).

Xếp ảnh theo chủ đề, **tên file ảnh chính là chữ hiện trên máy**:

```
BaiHoc\
  1 Gia đình\
    bố.jpg
    mẹ.jpg
    bà ngoại.jpg
    bà ngoại.m4a      <- không bắt buộc: giọng mẫu, cùng tên với ảnh
  2 Đồ chơi\
    con gấu bông.jpg
```

Chạy:

```
python tools\chuan_bi_the.py BaiHoc E:\
```

Công cụ tự cắt ảnh vuông, thu nhỏ, chuyển giọng nói về đúng định dạng và tạo thư mục `E:\hocnoi`.

## Cấu trúc thẻ nhớ (cho ai muốn tự sửa tay)

```
hocnoi/<chủ đề>/topic.txt     dòng đầu = tên chủ đề
hocnoi/<chủ đề>/cards.txt     mỗi dòng: c001|Con mèo
hocnoi/<chủ đề>/c001.jpg      ảnh 600x600, JPEG baseline
hocnoi/<chủ đề>/c001_s.jpg    ảnh nhỏ 200x200
hocnoi/<chủ đề>/c001.wav      giọng mẫu, WAV 16 kHz mono 16-bit (không bắt buộc)
```

## Biên dịch từ mã nguồn

ESP-IDF **v5.5.7** (bản cũ hơn như 5.5.2 thiếu API mà `esp_lvgl_port` cần).

```
idf.py set-target esp32p4
idf.py build
idf.py -p COM5 flash monitor
idf.py merge-bin -o be_tap_noi_full.bin     # tạo file nạp một lần
```

Mã nguồn trong `main/`:
- `audio.c` – phát WAV, ghi âm có tự phát hiện giọng nói (tự dừng khi bé nói xong, cắt khoảng lặng, tăng âm lượng giọng nhỏ).
- `content.c` – đọc chủ đề và thẻ từ thẻ nhớ.
- `ui.c` – giao diện LVGL 9, màn hình dọc 720x1280.
- `fonts/` – phông Be Vietnam Pro (đủ dấu tiếng Việt) và biểu tượng Font Awesome, tạo bằng `lv_font_conv`.

## Ghi công
- Phông chữ Be Vietnam Pro – SIL Open Font License.
- Biểu tượng Font Awesome Free 6 – SIL OFL 1.1 / CC BY 4.0.
- Hình bộ thẻ mẫu: OpenMoji (https://openmoji.org) – CC BY-SA 4.0.
