# Cyclops desktop bridge v1. Keep lifecycle authority in these existing functions.
case "${1:-}" in
  --gui-state)
    ensure_server_dir
    load_launcher_settings
    exec 9>"$STATE_DIR/cyclops-gui.lock"
    if flock -n 9; then
      refresh_launcher_state >/dev/null
    fi
    [[ -r "$LAUNCHER_STATE_FILE" ]] && cat "$LAUNCHER_STATE_FILE"
    exit 0
    ;;
  --gui-action)
    action="${2:-}"
    case "$action" in start|stop|restart|play|start-play|backup|update|rebuild|population|database-restart|repair-reader|account-console) ;; *) die "Unknown desktop action";; esac
    ensure_server_dir
    load_launcher_settings
    exec 9>"$STATE_DIR/cyclops-gui.lock"
    flock -n 9 || die "Another Cyclops desktop operation is running."
    case "$action" in
      start) server_start ;;
      stop)
        echo "Requesting world and authentication shutdown…"
        sudo systemctl --no-block stop "$WORLD_SERVICE" "$AUTH_SERVICE" || exit 1
        stop_started=$SECONDS
        while true; do
          stop_complete=1
          stop_summary=""
          for stop_unit in "$WORLD_SERVICE" "$AUTH_SERVICE"; do
            stop_info="$(systemctl show "$stop_unit" --property=ActiveState --property=MainPID)" || { echo "Cannot read shutdown status."; exit 1; }
            stop_state="$(sed -n 's/^ActiveState=//p' <<< "$stop_info")"
            stop_pid="$(sed -n 's/^MainPID=//p' <<< "$stop_info")"
            if [[ "$stop_pid" != 0 || ! "$stop_state" =~ ^(inactive|failed)$ ]]; then stop_complete=0; fi
            stop_summary+="${stop_unit}: ${stop_state} · "
          done
          if ((stop_complete)); then
            write_launcher_state STOPPED user_requested_stop
            echo "World and authentication services are stopped."
            break
          fi
          if ((SECONDS-stop_started >= 150)); then
            echo "Shutdown is still pending after 150 seconds. The launcher wait has ended; live service cards show the current state."
            exit 1
          fi
          echo "Stopping · $((SECONDS-stop_started))s elapsed · ${stop_summary}Saving the world may take up to two minutes."
          sleep 2
        done
        ;;
      restart) server_restart ;;
      play|start-play)
        WOW_GAME_DIR="${3:-$WOW_GAME_DIR}"
        if [[ -f "$WOW_GAME_DIR/Wow.exe" ]]; then WOW_EXE=Wow.exe
        elif [[ -f "$WOW_GAME_DIR/WoW.exe" ]]; then WOW_EXE=WoW.exe
        else die "Choose the folder containing Wow.exe in Settings."; fi
        if [[ "$action" == start-play ]]; then start_and_play
        else
          [[ "$(refresh_launcher_state)" == READY ]] || die "Server is not READY; WoW was not launched."
          if [[ -n "${CYCLOPS_CLIENT_LOG:-}" ]]; then
            wine_bin="$(command -v wine || command -v wine64 || true)"
            [[ -n "$wine_bin" ]] || die "Wine is not installed."
            cd "$WOW_GAME_DIR"
            setsid "$wine_bin" "$WOW_EXE" 9>&- </dev/null >"$CYCLOPS_CLIENT_LOG" 2>&1 &
            client_pid=$!
            sleep 2
            if ! kill -0 "$client_pid" 2>/dev/null; then
              wait "$client_pid" || { echo "WoW could not start. See the client launch log in Settings → Logs."; exit 1; }
            fi
            echo "WoW launch requested."
          else
            launch_wow
          fi
        fi
        ;;
      backup) run_installer_action --backup ;;
      update) run_installer_action --update ;;
      rebuild) native_rebuild ;;
      database-restart) database_restart ;;
      repair-reader) setup_launcher_database_reader ;;
      account-console)
        [[ "$(refresh_launcher_state)" == READY ]] || die "Start the server and wait for READY before creating an account."
        # GUI jobs must never wait for the terminal menu's Enter prompt.
        pause() { :; }
        world_console
        ;;
      population)
        target="${3:-}"
        [[ "$target" =~ ^[0-9]{1,4}$ ]] || die "Population must be a whole number from 0 to 5000."
        target=$((10#$target))
        ((target <= 5000)) || die "Population exceeds 5000."
        conf="$(ensure_active_conf playerbots.conf)"
        cp -p -- "$conf" "$(mktemp "$conf.before-population.XXXXXX")"
        set_conf_key "$conf" AiPlayerbot.MinRandomBots "$target"
        set_conf_key "$conf" AiPlayerbot.MaxRandomBots "$target"
        if server_is_online; then server_restart; fi
        echo "World population target saved: $target. The bot runtime will converge on the new target."
        ;;
    esac
    exit $?
    ;;
  *) main_menu ;;
esac
