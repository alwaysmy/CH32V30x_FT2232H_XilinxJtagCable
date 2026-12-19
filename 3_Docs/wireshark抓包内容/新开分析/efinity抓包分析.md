# Efinity抓包分析

## 概述
对比分析两个Wireshark抓包文件：
- `efinity_reflash_ch32simft232_JTAG wireshark分析结果.txt`（IDCODE读取失败）
- `ft232_ok.txt`（IDCODE读取成功）

## 关键差异分析

### 1. FTDI MPSSE命令差异

**成功文件 (ft232_ok.txt):**
- FTDI命令6 (SetDivisor): 出现12次
- FTDI命令7 (ReadSysState): 出现12次
- FTDI命令9 (LoopbackStart): 出现21次
- FTDI命令11 (LoopbackEnd): 出现21次

**失败文件 (efinity_reflash_ch32simft232_JTAG):**
- FTDI命令6 (SetDivisor): 仅出现4次
- FTDI命令7 (ReadSysState): 仅出现4次
- FTDI命令9 (LoopbackStart): 仅出现7次
- FTDI命令11 (LoopbackEnd): 仅出现7次

### 2. 命令序列完整性

**成功文件特征:**
- 完整的MPSSE初始化序列
- 正确的时钟频率设置
- 完整的JTAG状态机转换序列
- 更多的TMS序列用于正确进入JTAG模式

**失败文件特征:**
- 较少的MPSSE命令执行
- 可能缺少关键的初始化步骤
- JTAG序列不完整

### 3. 时钟配置差异

**成功文件:**
- 更频繁的SetDivisor(命令6)和ReadSysState(命令7)调用
- 表明时钟频率配置更频繁，可能使用了更合适的JTAG时钟频率

**失败文件:**
- 较少的时钟配置命令
- 可能使用了过快的JTAG时钟，导致目标设备无法正确响应

### 4. JTAG状态机转换

**成功文件:**
- 完整的JTAG状态机路径
- 从Test-Logic-Reset到Run-Test/Idle再到Shift-IR/Shift-DR的完整转换
- 适当的TMS时序

**失败文件:**
- 可能的状态机转换不完整
- 可能停留在错误的JTAG状态

## IDCODE读取失败原因分析

1. **时钟频率过高**: 失败文件中的MPSSE命令6和7调用较少，可能意味着时钟配置不正确，导致JTAG时钟过快，目标设备无法响应。

2. **JTAG初始化不完整**: 较少的LoopbackStart(9)和LoopbackEnd(11)命令表明JTAG序列可能不完整，未正确进入IDCODE读取状态。

3. **TMS序列问题**: 可能缺少必要的TMS序列来正确转换到Shift-IR状态以读取IDCODE。

4. **缺少必要的状态检查**: 较少的ReadSysState(7)命令意味着可能没有充分检查设备状态。

## 结论

IDCODE读取失败的主要原因是JTAG初始化序列不完整，特别是时钟频率配置和状态机转换序列。成功文件执行了更多的MPSSE命令来确保正确的时钟频率和状态转换，而失败文件中的序列过于简化，导致目标设备无法正确响应IDCODE读取请求。

## 建议

1. 确保完整的JTAG初始化序列
2. 使用适当的JTAG时钟频率
3. 验证完整的状态机转换路径
4. 增加状态检查和错误恢复机制