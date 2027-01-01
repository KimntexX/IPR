// Control script of IPR's Windows installer and maintenance tool (Qt Installer Framework, #89).

var InnoUninstallKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
                       + "org.ipr.ImageProcessingRoom.Windows.x64_is1\\UninstallString";

function Controller()
{
}

Controller.prototype.IntroductionPageCallback = function()
{
    // IPR 1.4 and earlier came with another installer: both cannot share the folder.
    if (installer.isInstaller() && installer.value(InnoUninstallKey, "") !== "") {
        QMessageBox.warning("ipr.previousInstaller", "IPR",
            qsTr("An earlier IPR, installed by its former installer, is on this computer.\n\n"
                 + "Uninstall it first from Windows Settings > Apps, then run this installer again. "
                 + "Your preferences, profiles and photos are kept."));
        gui.rejectWithoutPrompt();
        return;
    }
    // Files in use cannot be replaced: IPR closes before the copy.
    if (installer.isProcessRunning("appIPR.exe")) {
        QMessageBox.warning("ipr.running", "IPR",
            qsTr("IPR is open. Close it before continuing."));
    }
}

Controller.prototype.ReadyForInstallationPageCallback = function()
{
    if (installer.isProcessRunning("appIPR.exe")) {
        QMessageBox.warning("ipr.running", "IPR",
            qsTr("IPR is still open. Close it, then continue."));
        gui.clickButton(buttons.BackButton);
    }
}
