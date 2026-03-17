function Component() {}

Component.prototype.createOperations = function() {
    component.createOperations();

    if (systemInfo.productType === "windows") {
        // Desktop shortcut
        component.addOperation("CreateShortcut",
            "@TargetDir@/WzProxy.exe",
            "@DesktopDir@/WzProxy.lnk",
            "workingDirectory=@TargetDir@",
            "description=Telegram WebSocket Proxy");

        // Start Menu shortcut
        component.addOperation("CreateShortcut",
            "@TargetDir@/WzProxy.exe",
            "@StartMenuDir@/WzProxy.lnk",
            "workingDirectory=@TargetDir@",
            "description=Telegram WebSocket Proxy");

        // Autostart (optional — user can disable in tray)
        component.addOperation("CreateShortcut",
            "@TargetDir@/WzProxy.exe",
            "@UserStartMenuDir@/../Roaming/Microsoft/Windows/Start Menu/Programs/Startup/WzProxy.lnk",
            "workingDirectory=@TargetDir@");
    }
}
