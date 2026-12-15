// Skrip instalasi tanpa GUI untuk Qt SDK 1.2.1 (Installer Framework 1.x).
// CATATAN: belum diuji; API skrip installer lama bisa berbeda. Kalau gagal,
// pasang SDK sekali secara manual dan pakai cache (lihat komentar di build.yml).
function Controller() {
    installer.autoRejectMessageBoxes();
    installer.installationFinished.connect(function () { gui.clickButton(buttons.NextButton); });
}
Controller.prototype.WelcomePageCallback = function () { gui.clickButton(buttons.NextButton); }
Controller.prototype.CredentialsPageCallback = function () { gui.clickButton(buttons.NextButton); }
Controller.prototype.IntroductionPageCallback = function () { gui.clickButton(buttons.NextButton); }
Controller.prototype.TargetDirectoryPageCallback = function () {
    gui.currentPageWidget().TargetDirectoryLineEdit.setText("C:\\QtSDK");
    gui.clickButton(buttons.NextButton); }
Controller.prototype.ComponentSelectionPageCallback = function () { gui.clickButton(buttons.NextButton); }
Controller.prototype.LicenseAgreementPageCallback = function () {
    gui.currentPageWidget().AcceptLicenseRadioButton.setChecked(true);
    gui.clickButton(buttons.NextButton); }
Controller.prototype.StartMenuDirectoryPageCallback = function () { gui.clickButton(buttons.NextButton); }
Controller.prototype.ReadyForInstallationPageCallback = function () { gui.clickButton(buttons.NextButton); }
Controller.prototype.FinishedPageCallback = function () { gui.clickButton(buttons.FinishButton); }
