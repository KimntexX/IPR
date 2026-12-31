// The optional desktop shortcut.

function Component()
{
}

Component.prototype.createOperations = function()
{
    component.createOperations();
    component.addOperation("CreateShortcut", "@TargetDir@/bin/appIPR.exe", "@DesktopDir@/IPR.lnk",
                           "workingDirectory=@TargetDir@/bin", "description=Image Processing Room");
}
