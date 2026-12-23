# HypnoEndfield

將 HypnoWorker 1.4 的催眠互動邏輯與體位動畫（`AnimationClip` / Humanoid MuscleClip）導入 **Arknights: Endfield**（以 `EndfieldAnimationImporter` / EAI 既有的骨架、物理、吸附、表情與配對動畫規範為基準）。

## 目錄結構

- `G:\Project\HypnoEndfield\hypnoworker-git\` — Git 版控（編譯前產物、提取/重定向腳本、催眠狀態機與 EAI 整合層、設定與測試）
- `G:\Project\HypnoEndfield\artifact\` — 編譯成品與匯出交付物（EAI 相容動畫、配對預設 ZIP、催眠互動資料、驗證報告）
- `G:\Project\HypnoEndfield\tools\` — 輔助提取／檢查／轉換工具
- `G:\Project\HypnoEndfield\trash\` — 廢棄與可重建暫存檔
- `G:\Project\HypnoEndfield\git-release\` — **EAI 源碼唯讀參考（禁止修改）**
