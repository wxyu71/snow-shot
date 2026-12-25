function(snow_shot_add_nsis_running_app_test powershell script)
    add_test(NAME snow-shot-installer-running-app-tests
        COMMAND "${powershell}" -NoProfile -ExecutionPolicy Bypass -File "${script}")
    set_tests_properties(snow-shot-installer-running-app-tests PROPERTIES
        LABELS "unit;windows;installer-nsis" TIMEOUT 180)
endfunction()
