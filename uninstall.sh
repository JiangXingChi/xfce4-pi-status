#!/usr/bin/env bash
# Remove the Pi status extension and Xfce panel plugin installed by install.sh.
# Does not modify xfconf panel configuration or restart the panel.
set -euo pipefail

EXT_DEST="${HOME:?HOME is not set}/.pi/agent/extensions/pi-status.ts"
PANEL_SO_DEST="/usr/lib/xfce4/panel/plugins/libpi-status.so"
PANEL_DESKTOP_DEST="/usr/share/xfce4/panel/plugins/pi-status.desktop"

DRY_RUN=0

usage() {
    cat <<'EOF'
用法: ./uninstall.sh [--dry-run] [--help]

卸载 Pi 状态扩展和 Xfce 面板插件（只删除已安装文件）：
  1. ~/.pi/agent/extensions/pi-status.ts
  2. /usr/lib/xfce4/panel/plugins/libpi-status.so
  3. /usr/share/xfce4/panel/plugins/pi-status.desktop

选项:
  --dry-run   只打印将执行的操作，不实际删除、不调用 sudo
  --help      显示本帮助

说明:
  - 删除系统文件需要 root 权限，脚本会自动调用 sudo。
  - 脚本不会修改 xfconf 面板配置；如面板上仍引用该插件，请在面板首选项里移除，
    或手动编辑 panel-1/plugin-ids 后重启面板。
  - 脚本可安全重复运行（文件不存在时忽略）。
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

SUDO=()
if [ "$(id -u)" -ne 0 ]; then
    if [ "${DRY_RUN}" -eq 0 ] && ! command -v sudo >/dev/null 2>&1; then
        die "需要 root 权限删除系统文件，但找不到 sudo"
    fi
    SUDO=(sudo)
fi

echo "==> 删除 Pi 扩展"
run rm -f "${EXT_DEST}"

echo "==> 删除 Xfce 面板插件"
run_root rm -f "${PANEL_SO_DEST}" "${PANEL_DESKTOP_DEST}"

if [ "${DRY_RUN}" -eq 1 ]; then
    echo
    echo "dry-run 完成，未删除任何文件，未调用 sudo。"
    exit 0
fi

cat <<'EOF'

卸载完成。下一步（需手动操作，本脚本未修改面板配置）：
  1. 如面板上仍显示该插件，请在面板首选项里移除对应项，
     或手动从 panel-1/plugin-ids 中删掉该插件 id。
  2. 重启面板使改动生效。
EOF
