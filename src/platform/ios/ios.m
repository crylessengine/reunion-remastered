#include "platform/ios/ios.h"

#include <SDL3/SDL.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

// A file is a copy of ours, to delete; a folder is the player's own, opened
// for reading until the import is done with it.
static NSURL *picked;
static bool picked_folder;

void ios_import_finished(void)
{
    if (!picked)
        return;
    if (picked_folder)
        [picked stopAccessingSecurityScopedResource];
    else
        [NSFileManager.defaultManager removeItemAtURL:picked error:nil];
    picked = nil;
}

@interface ReunionPicker : NSObject <UIDocumentPickerDelegate>
@property(nonatomic) SDL_DialogFileCallback done;
@property(nonatomic) BOOL folder;
@end

// The picker doesn't keep its delegate.
static ReunionPicker *picker;

@implementation ReunionPicker

- (void)documentPicker:(UIDocumentPickerViewController *)controller
    didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *url = urls.firstObject;
    const char *files[2] = {NULL, NULL};
    if (url) {
        ios_import_finished();
        if (!self.folder || [url startAccessingSecurityScopedResource]) {
            picked = url;
            picked_folder = self.folder;
        }
        files[0] = url.fileSystemRepresentation;
    }
    self.done(NULL, files, -1);
    picker = nil;
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller
{
    const char *files[1] = {NULL};
    self.done(NULL, files, -1);
    picker = nil;
}

@end

void ios_choose_import(SDL_Window *window, bool folder, SDL_DialogFileCallback done)
{
    UIWindow *ui = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    if (!ui.rootViewController) {
        SDL_SetError("no window");
        done(NULL, NULL, -1);
        return;
    }
    picker = [ReunionPicker new];
    picker.done = done;
    picker.folder = folder;
    NSArray<UTType *> *types = @[ UTTypeFolder ];
    if (!folder) {
        UTType *iso = [UTType typeWithIdentifier:@"public.iso-image"];
        UTType *ext = [UTType typeWithFilenameExtension:@"iso"];
        NSMutableArray<UTType *> *t = [NSMutableArray arrayWithObject:UTTypeZIP];
        if (iso)
            [t addObject:iso];
        if (ext && ![ext isEqual:iso])
            [t addObject:ext];
        types = t;
    }
    UIDocumentPickerViewController *c =
        [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:!folder];
    c.delegate = picker;
    // Closed by one of its buttons, so the delegate always hears of it.
    c.modalInPresentation = YES;
    [ui.rootViewController presentViewController:c animated:YES completion:nil];
}
