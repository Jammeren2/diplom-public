#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Convert tables to text paragraphs in the unpacked document XML."""

import re

XML_PATH = r"C:\Users\my\Desktop\py\diplom\unpacked_doc\word\document.xml"

with open(XML_PATH, encoding="utf-8") as f:
    content = f.read()

PARA = """    <w:p w:rsidR="0096440A" w:rsidRDefault="000C69F8">
      <w:pPr>
        <w:spacing w:after="0" w:line="360" w:lineRule="auto"/>
        <w:ind w:firstLine="709"/>
        <w:jc w:val="both"/>
        <w:rPr>
          <w:lang w:val="ru-RU"/>
        </w:rPr>
      </w:pPr>
      <w:r>
        <w:rPr>
          <w:lang w:val="ru-RU"/>
        </w:rPr>
        <w:t xml:space="preserve">{text}</w:t>
      </w:r>
    </w:p>"""


def make_paras(texts):
    return "\n".join(PARA.format(text=t) for t in texts)


def find_table(text, n):
    """Return (start, end) of n-th <w:tbl>...</w:tbl> (1-indexed)."""
    matches = list(re.finditer(r'<w:tbl>', text))
    m = matches[n - 1]
    start = m.start()
    end = text.index('</w:tbl>', start) + len('</w:tbl>')
    return start, end


def find_caption_para(text, caption_marker, before_pos):
    """Find paragraph containing caption_marker before before_pos. Returns (start, end)."""
    region = text[:before_pos]
    # Find the paragraph containing the caption
    para_starts = [m.start() for m in re.finditer(r'<w:p[ >]', region)]
    for ps in reversed(para_starts):
        para_end = text.index('</w:p>', ps) + len('</w:p>')
        para_text = text[ps:para_end]
        if caption_marker in para_text:
            return ps, para_end
    return None, None


# ─── Fix inline references to tables ───────────────────────────────────────

content = content.replace(
    'Результаты сравнения приведены в таблице 1.',
    'Результаты сравнения представлены ниже.'
)
content = content.replace(
    'Сравнение характеристик плат приведено в таблице 2.',
    'Сравнение характеристик плат представлено ниже.'
)

# ─── Table 1 replacement ────────────────────────────────────────────────────

table1_text = [
    ('Система «Орион» ориентирована на крупные промышленные объекты. '
     'Стоимость внедрения и сложность настройки — высокие, масштабируемость — высокая. '
     'Открытый API с документацией, поддержка самодельных устройств и носимых датчиков (СИЗ), '
     'а также контроль микроклимата отсутствуют.'),
    ('Система «Страж NT» предназначена для малых объектов. '
     'Стоимость внедрения и сложность настройки — низкие, однако масштабируемость ограничена. '
     'API имеет ограниченные возможности, поддержка самодельных и носимых устройств отсутствует, '
     'контроль микроклимата реализован лишь частично.'),
    ('Предлагаемый комплекс нацелен на малые и средние предприятия. '
     'Стоимость внедрения и сложность настройки — низкие, масштабируемость — средняя. '
     'Комплекс предоставляет открытый задокументированный API, поддерживает самодельные устройства, '
     'носимые датчики в составе СИЗ (датчик удара) и реализует контроль микроклимата.'),
]

t1_start, t1_end = find_table(content, 1)
cap1_start, cap1_end = find_caption_para(content, 'Таблица 1 -', t1_start)

replacement1 = make_paras(table1_text)
content = content[:cap1_start] + replacement1 + '\n' + content[t1_end:]

# ─── Table 2 replacement ────────────────────────────────────────────────────

table2_text = [
    ('ESP8266 (Wemos D1 mini) выполнен на ядре Tensilica L106 с тактовой частотой 80/160 МГц, '
     'располагает около 80 КБ оперативной памяти и 4 МБ Flash-памяти. '
     'Поддерживает Wi-Fi 802.11 b/g/n (2,4 ГГц), интерфейсы I2C, SPI, UART и один АЦП; '
     'Bluetooth отсутствует. Рабочее напряжение — 3,3 В. '
     'В проекте микроконтроллер применяется в составе датчика удара.'),
    ('ESP32-C3 XIAO построен на ядре RISC-V с тактовой частотой 160 МГц, '
     'оснащён около 400 КБ оперативной памяти и 4 МБ Flash-памяти. '
     'Поддерживает Wi-Fi 802.11 b/g/n (2,4 ГГц), Bluetooth Low Energy 5.0, '
     'интерфейсы I2C, SPI, UART и АЦП. '
     'Рабочее напряжение — 3,3 В; предусмотрен разъём для подключения аккумулятора Li-Po. '
     'В проекте используется в составе станции воздуха.'),
]

t2_start, t2_end = find_table(content, 1)
cap2_start, cap2_end = find_caption_para(content, 'Таблица 2 -', t2_start)

replacement2 = make_paras(table2_text)
content = content[:cap2_start] + replacement2 + '\n' + content[t2_end:]

# ─── Table 3 replacement ────────────────────────────────────────────────────

table3_text = [
    ('Датчик удара включает следующие компоненты: микроконтроллер ESP8266 (Wemos D1 mini) '
     'с поддержкой Wi-Fi, инерциальный датчик ICM-45686 (акселерометр и гироскоп), '
     'ARGB-светодиоды NeoPixel для световой индикации, пьезоизлучатель для звуковой сигнализации, '
     'а также аккумулятор Li-Po и модуль зарядки TP4056 для автономного питания.'),
    ('Станция воздуха содержит микроконтроллер ESP32-C3 XIAO с поддержкой Wi-Fi и BLE, '
     'датчик BME280 для измерения температуры, влажности и атмосферного давления, '
     'пьезоизлучатель для звукового оповещения и переключатель управления питанием.'),
]

t3_start, t3_end = find_table(content, 1)
cap3_start, cap3_end = find_caption_para(content, 'Таблица 3 -', t3_start)

replacement3 = make_paras(table3_text)
content = content[:cap3_start] + replacement3 + '\n' + content[t3_end:]

# ─── Table 4 replacement ────────────────────────────────────────────────────

table4_text = [
    ('Группа маршрутов аутентификации включает: '
     'POST /api/v1/auth/register — регистрация пользователя; '
     'POST /api/v1/auth/login — вход в систему и выдача токенов доступа и обновления; '
     'POST /api/v1/auth/refresh — обновление токена доступа.'),
    ('Группа маршрутов управления устройствами: '
     'POST /api/v1/devices/register — регистрация устройства; '
     'POST /api/v1/devices/auth — авторизация устройства; '
     'POST /api/v1/devices/claim — привязка устройства к учётной записи пользователя; '
     'GET /api/v1/devices — получение списка устройств; '
     'GET /api/v1/devices/{uuid}/config — чтение конфигурации устройства; '
     'PUT /api/v1/devices/{uuid}/config — изменение конфигурации устройства.'),
    ('Группа маршрутов телеметрии: '
     'POST /api/v1/devices/{uuid}/impact/event — приём события удара от датчика; '
     'POST /api/v1/devices/{uuid}/air/data — приём показаний станции воздуха; '
     'GET /api/v1/devices/{uuid}/history/... — выборка истории измерений.'),
]

t4_start, t4_end = find_table(content, 1)
cap4_start, cap4_end = find_caption_para(content, 'Таблица 4 -', t4_start)

replacement4 = make_paras(table4_text)
content = content[:cap4_start] + replacement4 + '\n' + content[t4_end:]

# ─── Write result ────────────────────────────────────────────────────────────

with open(XML_PATH, 'w', encoding='utf-8') as f:
    f.write(content)

print("Done. Tables replaced with text paragraphs.")
print(f"Remaining tables: {len(re.findall('<w:tbl>', content))}")
