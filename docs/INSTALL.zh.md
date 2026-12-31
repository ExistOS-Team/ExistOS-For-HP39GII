# 安装、刷写与回退 · v5.1

[English](INSTALL.en.md) · [首页](../README.md) · [发布说明](../RELEASE_NOTES.md)

**仅适用于 HP 39gII。** 刷写前请先备份用户盘数据；务必成对使用同一工具链目录（推荐已验证的 `gcc14/`）或同一 Release 的 `OSLoader.sb` 与 `ExistOS.sys`，不要跨版本混用。

## 1. 核对固件文件

刷写只需要两个文件：`OSLoader.sb`（引导加载器）和 `ExistOS.sys`（系统镜像）。如果下载的是 Release 附件或本地复建包，先比对[发布说明](../RELEASE_NOTES.md)或 [V5.1-BUILDS.sha256](V5.1-BUILDS.sha256) 中的校验和：

```sh
sha256sum OSLoader.sb ExistOS.sys
```

## 2. 备份用户盘

1. 在计算器上保存工作并按 `SHIFT + ON` 关机。
2. **按住 `F2` 开机**，看到 **USB MSC Mode** 后接上电脑。
   ![USB MSC Mode](../Image/38.png)
3. 把整个用户盘复制到电脑备份（包含隐藏文件、`.bak`、`.dnb.md` 活页和 `.py` 脚本）。
4. 电脑端**安全弹出**磁盘，再按计算器上的 `VIEWS` 退出 USB 模式。

![MSC Drive](../Image/39.png) ![MSC Size](../Image/40.png)

> 默认固件关闭了 USB 充电（`EXISTOS_ENABLE_USB_CHARGING=OFF`），接线仅用于通信和供电；若系统弹出「需要格式化」，直接点取消。

## 3. 准备刷写工具

Release 附件已附带 Linux 下的 `sbloader` 与 `edb`。如果想在本机从源码编译（需要 `libusb-1.0` 和 `Crypto++` 开发库）：

```sh
make -C tools/sbtools sbloader
cmake -S tools/edb-unix -B build/edb
cmake --build build/edb --target edb
```

普通用户免 `sudo` 访问 USB 可参考仓库根目录的 `99-hp39gii.rules` 配置 udev 规则。

## 4. 进入维护模式并刷写

- **已装新版 ExistOS Loader**：关机后**按住 `F3` 开机**，松开电源键但继续按住 `F3`，直到屏幕显示 **USB EDB Maintenance**。
- **原厂系统首次刷入或 Loader 异常**：拔线取电池，按住 `ON/C` 插入 USB 线再松开，确认 `lsusb -d 066f:3770` 可见 HID 恢复设备。按住 `F3` 临时加载 Loader：

  ![HID Recovery Mode](../Image/0.png)

  ```sh
  ./sbloader -u 066f:3770 OSLoader.sb
  ```

  看到 **USB EDB Maintenance** 后松开 `F3`。

用 `lsblk -dn -o NAME,VENDOR,MODEL,SIZE,RO,TRAN` 确认计算器的 128 KiB 维护卷处于 `RO=0` 状态，然后依次写入：

1. **写入 Loader**（执行时**按住 `F3`**，写完重启回到 `RO=0` 的维护卷后再松开）：

   ```sh
   ./edb -r -s -f OSLoader.sb 1408 b
   ```

2. **写入 System**（出错立即停下排查，不要拔线或格式化）：

   ```sh
   ./edb -r -s -f ExistOS.sys 1984
   ```

3. 重启进入桌面后按 `F6 关于`，确认版本标识（已验证 `delivery/gcc14` 构建为 `Datum Sheet v8 +A3` / 底层 `v5.0 RC4/P2`；CI 构建为 `ExistOS v5.1 +A3`），并确认原有文档和脚本都能正常打开。

## 5. 回退到旧版本

使用升级前保留的旧版 `OSLoader.sb` 与 `ExistOS.sys`，按第 4 节同样的步骤成对写回即可。若屏幕提示 **No System Installed**，直接按住 `F3` 就能重新进入 EDB；若 Loader 无法启动，走 HID 临时加载路径恢复。
