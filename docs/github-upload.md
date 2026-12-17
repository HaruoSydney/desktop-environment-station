# 上传 GitHub

本目录是整理副本，不是自动发布结果。上传前不要把原工程、密码文件或虚拟环境拖入仓库。

## 发布前检查

在仓库根目录运行：

```powershell
py -3 .\tools\check_public_files.py
```

脚本检查公开文件清单、示例配置、Python 语法及常见私密文件；不能替代人工保密审查。

如果任何密码曾对外披露，应先轮换，再发布项目。配置好真实密码后的 `station_config.h`、`config.local.ps1`、`station.passwd` 与 CSV 均不提交。固件镜像也可能包含编译时的密码，不上传实际设备镜像。

## 方式 A：网页上传

在 GitHub 新建空仓库，建议名 `desktop-environment-station`，先选择 Private。使用 Add file → Upload files，将本目录中的文件和子目录上传，核对隐藏文件 `.gitignore`、`.gitattributes` 是否也包含。不要上传打包文件内部的父目录作为额外一级。

## 方式 B：Git 命令

仅在本整理目录执行；不要在原工程或工具链目录执行：

```powershell
git init -b main
git add .
git status --short
git diff --cached --stat
```

检查暂存文件列表无凭据、CSV、虚拟环境和编译产物后：

```powershell
git commit -m "Add ESP32-S3 environment station project"
git remote add origin https://github.com/<GITHUB_ACCOUNT>/desktop-environment-station.git
git push -u origin main
```

将 `<GITHUB_ACCOUNT>` 替换为实际账号，删除尖括号。仓库可见性和许可证由项目所有者决定；本整理包未擅自添加 MIT 等授权。若未来开源，需要先确认代码和第三方内容的许可条件，再添加 LICENSE。当前未作开源授权。

## 本包脱敏范围

公开文本及 DOCX/PDF 均使用占位符，不保留原 LAN IP、本机路径、个人测试日期、测量数据或原源码指纹。运行前按 [配置清单](configuration.md) 在本地填写真实字段。先执行静态检查，再检查暂存文件列表；.gitignore 不会自动清除已提交的历史内容。
