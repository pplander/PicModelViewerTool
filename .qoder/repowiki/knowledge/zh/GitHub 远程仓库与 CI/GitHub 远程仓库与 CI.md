---
kind: external_dependency
name: GitHub 远程仓库与 CI
slug: github
category: external_dependency
category_hints:
    - vendor_identity
scope:
    - '**'
---

### ...
- 项目远程仓库地址为 https://github.com/pplander/PicModelViewerTool.git，通过 `git push` 推送；CI 工作流 `.github/workflows/ci.yml` 在 push / pull_request 到 main 分支时触发。
- 构建产物以 Release 配置输出到 `build/bin/Release/PicModelViewerTool.exe`，并通过 GitHub Releases 发布带 tag 的 release 包（含 exe 及打包好的运行时）。
- 注意：CI 中 headless 测试会排除 Loader / Render / Viewers / NodeEditor / MainWindow 等需要真实 OpenGL 上下文的功能用例，这些需在本地有 GPU 的机器上运行。