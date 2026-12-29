#!/usr/bin/env bash
# Install the Pi status extension and Xfce panel plugin for the current machine.
# Does not modify xfconf panel configuration and does not restart the panel.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"

EXT_SRC="${SCRIPT_DIR}/subs/pi-extension/src/pi-status.ts"
EXT_DEST_DIR="${HOME:?HOME is not set}/.pi/agent/extensions"
EXT_DEST="${EXT_DEST_DIR}/pi-status.ts"

PANEL_SRC_DIR="${SCRIPT_DIR}/subs/xfce-panel-plugin/src"
PANEL_SO="${SCRIPT_DIR}/subs/xfce-panel-plugin/output/libpi-status.so"
PANEL_DESKTOP_SRC="${PANEL_SRC_DIR}/pi-status.desktop.in"
PANEL_SO_DEST="/usr/lib/xfce4/panel/plugins/libpi-status.so"
PANEL_DESKTOP_DEST="/usr/share/xfce4/panel/plugins/pi-status.desktop"

DRY_RUN=0

usage() {
    cat <<'EOF'
用法: ./install.sh [--dry-run] [--help]

安装 Pi 状态扩展和 Xfce 面板插件：
  1. 扩展：subs/pi-extension/src/pi-status.ts
           -> ~/.pi/agent/extensions/pi-status.ts
  2. 面板插件：编译 subs/xfce-panel-plugin/src，然后安装
     - libpi-status.so      -> /usr/lib/xfce4/panel/plugins/libpi-status.so
     - pi-status.desktop    -> /usr/share/xfce4/panel/plugins/pi-status.desktop

选项:
  --dry-run   只打印将执行的操作，不实际写入、不调用 sudo
  --help      显示本帮助

说明:
  - 写入系统目录需要 root 权限，脚本会自动调用 sudo。
  - 脚本不会修改 xfconf 面板配置，也不会重启面板；安装完成后会打印下一步提示。
  - 脚本可安全重复运行。
EOF
}

run() {
    if [ "${DRY_RUN}" -eq 1 ]; then
        local out="[dry-run]"
        local arg
        for arg in "$@"; do
            out+=" $(printf '%q' "${arg}")"
        done
        printf '%s\n' "${out}"
    else
        "$@"
    fi
}

run_root() {
    if [ "${#SUDO[@]}" -gt 0 ]; then
        run "${SUDO[@]}" "$@"
    else
        run "$@"
    fi
}

die() {
    printf '错误: %s\n' "$*" >&2
    exit 1
}

while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run)
            DRY_RUN=1
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf '未知选项: %s\n\n' "$1" >&2
            usage >&2
            exit 2
            ;;
    esac
    shift
done

[ -f "${EXT_SRC}" ] || die "找不到扩展源码: ${EXT_SRC}"
[ -f "${PANEL_SRC_DIR}/pi-status.c" ] || die "找不到插件源码: ${PANEL_SRC_DIR}/pi-status.c"
[ -f "${PANEL_DESKTOP_SRC}" ] || die "找不到桌面描述文件: ${PANEL_DESKTOP_SRC}"

if [ "${DRY_RUN}" -eq 0 ]; then
    for tool in make gcc pkg-config install; do
        command -v "${tool}" >/dev/null 2>&1 || die "缺少命令: ${tool}"
    done
fi

SUDO=()
if [ "$(id -u)" -ne 0 ]; then
    if [ "${DRY_RUN}" -eq 0 ] && ! command -v sudo >/dev/null 2>&1; then
        die "需要 root 权限安装系统文件，但找不到 sudo"
    fi
    SUDO=(sudo)
fi

echo "==> 安装 Pi 扩展"
run mkdir -p "${EXT_DEST_DIR}"
run install -m 0644 "${EXT_SRC}" "${EXT_DEST}"

echo "==> 编译 Xfce 面板插件"
run make -C "${PANEL_SRC_DIR}" clean
run make -C "${PANEL_SRC_DIR}" CC=gcc
if [ "${DRY_RUN}" -eq 0 ]; then
    [ -f "${PANEL_SO}" ] || die "编译未生成 ${PANEL_SO}"
fi

echo "==> 安装 Xfce 面板插件"
run_root install -D -m 0755 "${PANEL_SO}" "${PANEL_SO_DEST}"
run_root install -D -m 0644 "${PANEL_DESKTOP_SRC}" "${PANEL_DESKTOP_DEST}"

if [ "${DRY_RUN}" -eq 1 ]; then
    echo
    echo "dry-run 完成，未写入任何文件，未调用 sudo。"
    exit 0
fi

cat <<EOF

安装完成。下一步（需手动操作，本脚本未修改面板配置）：
  1. 新开 Pi 会话，或在 Pi 中执行 /reload，使扩展生效。
  2. 在 Xfce 面板首选项中添加新项「Pi 状态」，或手动把插件加入 panel-1/plugin-ids。
  3. 重启面板（例如结束旧 xfce4-panel 进程，由 xfce4-session 自动拉起）。
已安装文件：
  ${EXT_DEST}
  ${PANEL_SO_DEST}
  ${PANEL_DESKTOP_DEST}
EOF
