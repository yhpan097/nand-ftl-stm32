# NAND-FTL-stm32

在 STM32F411 上操作暫存器驅動一顆SPI NAND（W25N01KV），並實作FTL，包含位址映射、斷電恢復、垃圾回收。
<img src="docs/hardware.png" width="300">

## 主要項目

- **NAND 驅動**：SPI + DMA，讀寫、擦除、Bad Block檢查
- **FTL**：
  - L2P 位址映射
  - 垃圾回收: Greedy / Cost-Benefit victim選擇，搭配冷熱資料分離
  - 斷電恢復: 開機掃描 NAND 重建映射表，用 CRC 排除寫到一半的頁

## 實驗結果

| 項目 | 結果 | 方法 |
|---|---|---|
| 寫入中隨機拔電 30 次 | **沒有資料遺失** | 開機重建映射表 |
| WAF（冷熱混合寫入） | 1.96 → **1.42** | 冷熱資料分離 + Cost-Benefit |
| 單次寫入時間 | 約 37 ms → **約 5.5 ms** | SPI 4 MHz + DMA、硬體 CRC|

<img src="docs/greedy_vs_cb.png" width="500">

Cost-Benefit 單獨使用沒有效果，搭配冷熱分離(2 streams) 才能降低 WAF。

-64 個 block、OP 40%

-冷熱混合寫入為 80% 的寫入集中在 10% 的 LBA

## 除錯案例

### 斷電後 GC 無可用 block，導致無法寫入

- **現象**：隨機斷電測試時 (設定剩餘一個空白block觸發GC)，開機後資料全部正確，但第一筆寫入就失敗
- **原因**：斷電發生在 GC 取得最後一個空白 block 之後、擦除 victim 之前。開機後已無空白 block，GC 無法搬移資料
- **解法**：保留的空白 block 由 1 個增為 2 個。一次 GC 最多使用 1 個，因此任何時間點斷電都至少剩 1 個
### GC 選錯 victim，WAF 偏高

- **現象**：熱資料集中寫入時，WAF 高達 1.81
- **原因**：已寫滿的 active block 也被排除，GC 只能選有效頁很多的 block
- **解法**：只排除尚未寫滿的 active block，WAF 降到 1.04

## 程式架構

| 檔案 | 內容 |
|---|---|
| `ftl.c` | FTL |
| `nand.c` | W25N01KV 驅動 |
| `spi.c`、`crc.c` | SPI + DMA、硬體 CRC |
| `test.c` | 測試：基本讀寫、GC、寫完斷電、中途斷電、隨機拔電 |

## 使用方式
| W25N01KV | NUCLEO-F411RE |
|---|---|
| CLK / DO / DI | PB3 / PB4 / PB5 |
| /CS | PB6 |
| VCC | 3V3 |
| GND | GND |
1. 依上表接線，按鍵一端接 PA8、另一端接 GND
2. 用 STM32CubeIDE 匯入專案，在 `Inc/test.h` 選擇 `TEST_MODE`
3. 燒錄後 LD2 恆亮 = 通過，快閃 = 失敗

## 限制

未考慮磨損平均、寫入失敗時更換 block。

## 參考資料
**手冊**
- STM32F411 Reference Manual（RM0383）
- Cortex-M4 Programming Manual（PM0214）
- Winbond W25N01KV Datasheet

**書籍與文章**
- SSDFans，《深入淺出 SSD：固態存儲核心技術、原理與實戰》
- M. Rosenblum, J. Ousterhout, The Design and Implementation of a Log-Structured File System, 1991
- M.-L. Chiang, P. C. H. Lee, R.-C. Chang, Using Data Clustering to Improve Cleaning Performance for Flash Memory, 1998
