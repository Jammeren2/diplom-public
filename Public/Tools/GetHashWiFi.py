import zlib

ssid = "Beeline"
password_length = 9

seed = f"{ssid}{password_length}"
print(str(zlib.crc32(seed.encode("utf-8")) & 0xFFFFFFFF))