#!/usr/bin/env python3
"""
Chuẩn bị thẻ học cho máy "Bé Tập Nói" (M5Stack Tab5).

Cách dùng:
  1. Tạo một thư mục, trong đó mỗi CHỦ ĐỀ là một thư mục con, đặt tên theo chủ đề:
        BaiHoc/
          1 Con vật/
            con mèo.jpg
            con chó.png
            con chó.mp3      (không bắt buộc: giọng bố mẹ, cùng tên với ảnh)
          2 Đồ ăn/
            quả chuối.jpg
     - Tên ảnh chính là chữ hiện trên máy.
     - Số ở đầu tên thư mục chủ đề (vd "1 ", "2 ") chỉ để sắp thứ tự, sẽ được bỏ đi.
     - Không có file tiếng cũng được: bố mẹ giữ nút "Nghe" 2 giây trên máy để ghi âm.
  2. Chạy:   python chuan_bi_the.py BaiHoc  E:\\
     (E:\\ là thẻ nhớ; hoặc một thư mục bất kỳ rồi chép thư mục "hocnoi" vào thẻ nhớ.)

Cần: Python 3.8+, Pillow (pip install pillow). Để chuyển mp3/m4a cần ffmpeg.
"""
import os
import re
import shutil
import subprocess
import sys
import unicodedata
import wave

try:
    from PIL import Image, ImageOps
except ImportError:
    sys.exit("Thiếu thư viện Pillow. Chạy:  pip install pillow")

IMG_EXT = {".jpg", ".jpeg", ".png", ".webp", ".bmp", ".gif"}
AUDIO_EXT = {".wav", ".mp3", ".m4a", ".aac", ".ogg", ".opus", ".flac", ".amr", ".3gp"}
BIG, SMALL = 600, 200


def nfc(s):
    return unicodedata.normalize("NFC", s)


def nice_label(name):
    name = nfc(re.sub(r"\s+", " ", name.replace("_", " ")).strip())
    return name[:1].upper() + name[1:]


def topic_name(folder):
    return nice_label(re.sub(r"^\s*\d+[\s._-]*", "", folder)) or folder


def make_square(img, size):
    img = ImageOps.exif_transpose(img)
    if img.mode in ("RGBA", "LA", "P"):
        img = img.convert("RGBA")
        bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
        bg.alpha_composite(img)
        img = bg
    img = img.convert("RGB")
    img.thumbnail((size, size), Image.LANCZOS)
    out = Image.new("RGB", (size, size), (255, 255, 255))
    out.paste(img, ((size - img.width) // 2, (size - img.height) // 2))
    return out


def save_jpeg(img, path):
    # baseline (not progressive) JPEG: the device decoder needs this
    img.save(path, "JPEG", quality=88, progressive=False, optimize=True, subsampling=2)


def is_good_wav(path):
    try:
        with wave.open(path) as w:
            return w.getsampwidth() == 2 and w.getnchannels() == 1 and w.getframerate() == 16000
    except Exception:
        return False


def convert_audio(src, dst, ffmpeg):
    if ffmpeg:
        cmd = [ffmpeg, "-y", "-loglevel", "error", "-i", src, "-ac", "1", "-ar", "16000",
               "-sample_fmt", "s16", "-af", "silenceremove=start_periods=1:start_threshold=-45dB,"
               "areverse,silenceremove=start_periods=1:start_threshold=-45dB,areverse,loudnorm",
               dst]
        r = subprocess.run(cmd)
        return r.returncode == 0
    if src.lower().endswith(".wav") and is_good_wav(src):
        shutil.copyfile(src, dst)
        return True
    print(f"   ! Bỏ qua tiếng '{os.path.basename(src)}': cần cài ffmpeg để chuyển định dạng.")
    return False


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(1)
    src_root, dst_base = sys.argv[1], sys.argv[2]
    dst_root = os.path.join(dst_base, "hocnoi")
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        print("(Không thấy ffmpeg: chỉ dùng được file .wav 16 kHz mono có sẵn.)")

    topics = sorted(d for d in os.listdir(src_root) if os.path.isdir(os.path.join(src_root, d)))
    if not topics:
        sys.exit("Không thấy thư mục chủ đề nào trong " + src_root)
    os.makedirs(dst_root, exist_ok=True)

    total = 0
    for ti, folder in enumerate(topics, 1):
        src_dir = os.path.join(src_root, folder)
        files = sorted(os.listdir(src_dir), key=lambda f: nfc(f).lower())
        images = [f for f in files if os.path.splitext(f)[1].lower() in IMG_EXT]
        if not images:
            continue
        audio = {nfc(os.path.splitext(f)[0]).lower(): f for f in files
                 if os.path.splitext(f)[1].lower() in AUDIO_EXT}
        tdir = os.path.join(dst_root, f"{ti:02d}")
        os.makedirs(tdir, exist_ok=True)
        name = topic_name(nfc(folder))
        print(f"Chủ đề {ti:02d}: {name}")
        lines = []
        for ci, img_name in enumerate(images, 1):
            base = os.path.splitext(img_name)[0]
            cid = f"c{ci:03d}"
            label = nice_label(base)
            try:
                with Image.open(os.path.join(src_dir, img_name)) as im:
                    save_jpeg(make_square(im, BIG), os.path.join(tdir, cid + ".jpg"))
                    save_jpeg(make_square(im, SMALL), os.path.join(tdir, cid + "_s.jpg"))
            except Exception as e:
                print(f"   ! Không đọc được ảnh {img_name}: {e}")
                continue
            a = audio.get(nfc(base).lower())
            voice = ""
            if a and convert_audio(os.path.join(src_dir, a), os.path.join(tdir, cid + ".wav"), ffmpeg):
                voice = " (có tiếng)"
            lines.append(f"{cid}|{label}")
            print(f"   {cid}  {label}{voice}")
            total += 1
        with open(os.path.join(tdir, "topic.txt"), "w", encoding="utf-8") as f:
            f.write(name + "\n")
        with open(os.path.join(tdir, "cards.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
    print(f"\nXong: {total} thẻ trong {dst_root}")
    print("Cắm thẻ nhớ vào Tab5 rồi bật máy (hoặc giữ chữ 'Bé Tập Nói' 2 giây để tải lại).")


if __name__ == "__main__":
    main()
