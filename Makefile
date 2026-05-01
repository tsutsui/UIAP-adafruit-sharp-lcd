# Target binary name.
TARGET := uiap_lcd_demo

# Application sources.
ADDITIONAL_C_FILES += \
	ls013_lcd.c \
	tick1m.c \
	uiap_image.c \
	uiap_zx0_wrap.c \
	dzx0_official.c \
	image_data.c

# ch32fun build system.
TARGET_MCU?=CH32V003
UIAP_BOOTLOADER_VIDPID?=0x1209b803
FLASH_COMMAND?=$(MINICHLINK)/minichlink -c $(UIAP_BOOTLOADER_VIDPID) -w $< $(WRITE_SECTION) -b

CH32FUN_DIR?=ch32fun/ch32fun
include $(CH32FUN_DIR)/ch32fun.mk

all: $(TARGET).bin

clean : cv_clean

# ビルド後に minichlink で書き込み実行 (NetBSDの場合 要 sudo)
flash : cv_flash

# 160x90 または 90x160 の raw pbm 画像ファイルから表示用データを生成するツール
pbm2uiap_zx0:	pbm2uiap_zx0.c
	$(CC) -Wall -O -o pbm2uiap_zx0 pbm2uiap_zx0.c
