#include "ui/Studio.h"
#include "dsp/Devices.h"

namespace ghovlz {

void Studio::insertLibraryItem(int id,int channel,int slot) {
    // Resolve the drop destination before touching selection or consuming
    // a pending insert position in the picker.
    auto* destination=track(channel);
    if(!destination || slot < -1 || slot>int(destination->devices.size())) {
        status="That insertion point is no longer available";
        return;
    }
    if(pluginBrowserOpen || pluginSetup || tagOpen) return;
    if(e.recording()) {
        status="Stop recording before adding a device";
        return;
    }
    stopLibraryAudition(true);
    if(id>=bankBase) {insertBankItem(id,channel,slot);return;}
    if(id>=1000) {
        if(libraryFilter==3 && bank.listingPlugins()) {openPluginBank(id-1000);return;}
        // Plug-in loading can fail. Commit selection and close the picker
        // only after the host has actually published a working device.
        run(Action::PluginInsert,id-1000,channel,slot);
        return;
    }
    static const auto types=nativeDeviceTypes();
    if(id<0 || (id>=int(types.size()) && !libraryPreset(id))) {
        status="This device is no longer in the library";
        return;
    }
    const auto* patch=libraryPreset(id);
    const int index=patch?patch->device:id;
    if(index<0 || index>=int(types.size())) {status="Invalid library entry";return;}
    if(!acceptsNative(destination->type,types[index])) {status=instrumentWarning;return;}
    if(channel!=row) select(channel,0);
    insertBefore=slot;
    nativeCursor=-1;
    // Keep the native action's default MIDI ordering, patch and undo logic.
    run(Action::Insert,id);
}

} // namespace ghovlz
