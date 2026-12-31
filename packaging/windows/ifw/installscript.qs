// IPR itself: its Start menu entries, removed with it.

function Component()
{
}

Component.prototype.createOperations = function()
{
    component.createOperations();
    component.addOperation("CreateShortcut", "@TargetDir@/bin/appIPR.exe", "@StartMenuDir@/IPR.lnk",
                           "workingDirectory=@TargetDir@/bin", "description=Image Processing Room");
    component.addOperation("CreateShortcut", "@TargetDir@/maintenancetool.exe",
                           "@StartMenuDir@/" + qsTr("IPR components and updates") + ".lnk",
                           "workingDirectory=@TargetDir@");
}
