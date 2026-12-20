#include "ui/Studio.h"
#include "dsp/Devices.h"
#include <algorithm>

namespace ghovlz {
namespace {
using A=Action;

}

void Studio::nativeCommand(A action,int i) {
    const auto reset=[&] {stopLibraryAudition(true);libraryTop=pickerTop=0;nativeCursor=-1;};
    switch (action) {
    case A::BankSource: chooseBank(i);return;
    case A::BankBack: chooseBank(PreviewBank::Vst);return;
    case A::BankRefresh: reloadBank();return;
    case A::BankFolder: request=action;return;
    case A::AutoListen:
        audition.automatic=!audition.automatic;
        stopLibraryAudition();
        status=audition.automatic?"Auto preview on   /   Double-click to insert":"Auto preview off   /   Click to insert";
        break;
    case A::ListenPreset: {
        if(fileBrowser()) {
            const auto list=activeFiles().search(nativeQuery,nativeFavoritesOnly);
            if(list.empty()) return;
            const auto pos=nativeCursor>=0 && nativeCursor<int(list.size())?nativeCursor:
                std::clamp(libraryTop,0,int(list.size())-1);
            listenPreset(i>=fileBase?i:fileBase+list[pos]);
            return;
        }
        const auto& list=libraryResults();
        if(libraryFilter!=3 || list.empty()) return;
        const int pos=nativeCursor>=0 && nativeCursor<int(list.size())?nativeCursor:
                      std::clamp(picking?pickerTop:libraryTop,0,int(list.size())-1);
        listenPreset(i>=0?i:list[pos]);
        break;
    }
    case A::LibraryFilter:
        if (i<0 || i>3) return;
        if(fileBrowser()) {waveFilesOpen=midiFilesOpen=false;nativeQuery.clear();nativeFavoritesOnly=false;}
        if(i!=3 && libraryFilter==3) {
            bank.cancel.request_stop();bank.pending=false;
            bank.provider={};bank.source=PreviewBank::Stock;bank.rows.clear();
            libraryCache={};
        }
        libraryFilter=i;
        reset();
        audition.focused=i==3;
        break;
    case A::PickerScroll:
        pickerTop=std::clamp(pickerTop+i,0,pickerCount);
        nativeCursor=-1;
        break;
    case A::NativeSearch:
        if (!nativeSearchFocus) nativeCursor=-1;
        nativeSearchFocus=true;
        break;
    case A::NativeClear:
        if(i==1) {libraryFilter=0;nativeFavoritesOnly=false;}
        nativeQuery.clear();
        nativeSearchFocus=true;
        reset();
        break;
    case A::NativeComplete: {
        if(fileBrowser()) return;
        const auto choices=librarySuggestions();
        if (i>=0 && i<int(choices.size())) {
            nativeQuery=completeQuery(nativeQuery,choices[i]);
            nativeSearchFocus=true;
            reset();
        }
        break;
    }
    case A::NativeFavorite: {
        const auto key=browserItem(i).key;
        if (key.empty()) return;
        auto& favorites=deviceSearch.favorites;
        if (!favorites.erase(key)) favorites.insert(key);
        if (nativeFavoritesOnly) {nativeCursor=-1;stopLibraryAudition(true);}
        break;
    }
    case A::NativeFavorites:
        nativeFavoritesOnly=!nativeFavoritesOnly;
        reset();
        break;
    case A::NativeMove:
    case A::NativeAccept: {
        const bool midi=fileBrowser(); // Both file tabs use the same filtered row indices.
        const auto files=midi?activeFiles().search(nativeQuery,nativeFavoritesOnly):std::vector<int>{};
        const auto& matches=midi?files:libraryResults();
        const int count=int(matches.size());
        if (!count) return;
        auto& top=picking?pickerTop:libraryTop;
        const int visible=std::clamp(picking?pickerRows:count-libraryCount,1,count);
        const int first=std::clamp(top,0,count-visible);
        const bool heard=action==A::NativeAccept && (midi || libraryFilter==3) &&
                         nativeCursor>=0 && nativeCursor<count && matches[nativeCursor]+(midi?fileBase:0)==audition.id;
        if(!heard && (nativeCursor<first || nativeCursor>=first+visible)) nativeCursor=-1;
        if (action==A::NativeAccept) {
            const int pos=nativeCursor<0?first:nativeCursor;
            nativeSearchFocus=false;
            nativeCursor=-1;
            if(midi) {
                const auto path=activeFiles().files[matches[pos]].path;
                if(waveFilesOpen) importWavePath(path,-1,-1);
                else importMidiPath(path,-1,-1);
            } else insertLibraryItem(matches[pos],row,insertBefore);
            return;
        }
        const int pos=nativeCursor<0?first+(i<0?visible-1:0):nativeCursor+i;
        nativeCursor=std::clamp(pos,0,count-1);
        top=std::clamp(first,nativeCursor-visible+1,nativeCursor);
        if(midi) {
            if(audition.automatic) listenPreset(fileBase+matches[nativeCursor],false);
            else {stopLibraryAudition(true);audition.focused=true;}
        } else if(libraryFilter==3) {
            if(bank.listingPlugins()) {audition.focused=true;}
            else if(audition.automatic) listenPreset(matches[nativeCursor],false);
            else if(matches[nativeCursor]!=audition.id) {
                stopLibraryAudition(true);
                audition.focused=true;
            }
        }
        break;
    }
    default: return;
    }
    targets.clear();
}
} // namespace ghovlz
