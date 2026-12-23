#include "platform/ios/ios.h"

#include <SDL3/SDL.h>
#import <GameController/GameController.h>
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

bool ios_hardware_keyboard(void)
{
    return GCKeyboard.coalescedKeyboard != nil;
}

@interface ReunionKeyboard : UIView
@property(nonatomic) BOOL capitals;
@property(nonatomic) NSMutableArray<UIButton *> *letters;
@end

static ReunionKeyboard *keyboard;

static void send_key(SDL_Window *window, SDL_Keycode key, SDL_Scancode scancode)
{
    SDL_Event e = {0};
    e.key.windowID = SDL_GetWindowID(window);
    e.key.key = key;
    e.key.scancode = scancode;
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.down = true;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP;
    e.key.down = false;
    SDL_PushEvent(&e);
}

@implementation ReunionKeyboard {
    SDL_Window *window;
}

- (UIButton *)button:(NSString *)title action:(SEL)action
{
    UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
    [b setTitle:title forState:UIControlStateNormal];
    [b setTitleColor:[UIColor colorWithRed:0.45 green:0.72 blue:1 alpha:1]
            forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont monospacedSystemFontOfSize:24 weight:UIFontWeightMedium];
    b.backgroundColor = [UIColor colorWithRed:0.02 green:0.09 blue:0.12 alpha:1];
    b.layer.borderColor = [UIColor colorWithRed:0.18 green:0.48 blue:0.5 alpha:1].CGColor;
    b.layer.borderWidth = 2;
    // On touch, as keyboards do: quick typing never misses a letter.
    [b addTarget:self action:action forControlEvents:UIControlEventTouchDown];
    return b;
}

- (instancetype)initWithWindow:(SDL_Window *)w
{
    self = [super initWithFrame:CGRectZero];
    window = w;
    self.letters = [NSMutableArray array];
    self.multipleTouchEnabled = YES;
    self.backgroundColor = [UIColor colorWithWhite:0 alpha:0.92];
    UIStackView *rows = [UIStackView new];
    rows.axis = UILayoutConstraintAxisVertical;
    rows.distribution = UIStackViewDistributionFillEqually;
    rows.spacing = 6;
    for (NSString *line in @[ @"1234567890", @"qwertyuiop", @"asdfghjkl", @"zxcvbnm" ]) {
        UIStackView *row = [UIStackView new];
        row.distribution = UIStackViewDistributionFillEqually;
        row.spacing = 6;
        for (NSUInteger i = 0; i < line.length; i++) {
            UIButton *b = [self button:[line substringWithRange:NSMakeRange(i, 1)]
                                action:@selector(letter:)];
            [self.letters addObject:b];
            [row addArrangedSubview:b];
        }
        if ([line hasPrefix:@"a"])
            [row addArrangedSubview:[self button:@"\u232B" action:@selector(erase)]];
        if ([line hasPrefix:@"z"]) {
            [row insertArrangedSubview:[self button:@"\u21E7" action:@selector(shift)] atIndex:0];
            [row addArrangedSubview:[self button:@"Hide" action:@selector(hide)]];
        }
        [rows addArrangedSubview:row];
    }
    UIStackView *last = [UIStackView new];
    last.spacing = 6;
    UIButton *space = [self button:@"Space" action:@selector(space)];
    UIButton *enter = [self button:@"Return" action:@selector(enter)];
    [last addArrangedSubview:space];
    [last addArrangedSubview:enter];
    [space.widthAnchor constraintEqualToAnchor:enter.widthAnchor multiplier:3].active = YES;
    [rows addArrangedSubview:last];

    rows.translatesAutoresizingMaskIntoConstraints = NO;
    [self addSubview:rows];
    [NSLayoutConstraint activateConstraints:@[
        [rows.topAnchor constraintEqualToAnchor:self.topAnchor constant:8],
        [rows.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-22],
        [rows.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:8],
        [rows.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-8],
    ]];
    self.capitals = YES;  // names start with one
    [self label];
    return self;
}

- (void)label
{
    for (UIButton *b in self.letters) {
        NSString *t = [b titleForState:UIControlStateNormal];
        [UIView performWithoutAnimation:^{
            [b setTitle:self.capitals ? t.uppercaseString : t.lowercaseString
                forState:UIControlStateNormal];
            [b layoutIfNeeded];
        }];
    }
}

- (void)text:(char)c
{
    // The event keeps the pointer, so the text has to outlive it.
    static char texts[128][2];
    texts[c & 127][0] = c;
    SDL_Event e = {0};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(window);
    e.text.text = texts[c & 127];
    SDL_PushEvent(&e);
}

- (void)letter:(UIButton *)b
{
    [self text:(char)[[b titleForState:UIControlStateNormal] characterAtIndex:0]];
    if (self.capitals) {
        self.capitals = NO;
        [self label];
    }
}

- (void)space
{
    [self text:' '];
}

- (void)shift
{
    self.capitals = !self.capitals;
    [self label];
}

- (void)erase
{
    send_key(window, SDLK_BACKSPACE, SDL_SCANCODE_BACKSPACE);
}

- (void)enter
{
    send_key(window, SDLK_RETURN, SDL_SCANCODE_RETURN);
}

- (void)hide
{
    ios_keyboard_hide();
}

// Touches between the keys are not the game's.
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
}

@end

void ios_keyboard_show(SDL_Window *window, bool top)
{
    if (keyboard)
        return;
    UIWindow *ui = (__bridge UIWindow *)SDL_GetPointerProperty(
        SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIView *view = ui.rootViewController.view;
    if (!view)
        return;
    keyboard = [[ReunionKeyboard alloc] initWithWindow:window];
    keyboard.translatesAutoresizingMaskIntoConstraints = NO;
    [view addSubview:keyboard];
    [NSLayoutConstraint activateConstraints:@[
        [keyboard.leadingAnchor constraintEqualToAnchor:view.leadingAnchor],
        [keyboard.trailingAnchor constraintEqualToAnchor:view.trailingAnchor],
        [keyboard.heightAnchor constraintEqualToAnchor:view.heightAnchor multiplier:0.38],
        top ? [keyboard.topAnchor constraintEqualToAnchor:view.topAnchor]
            : [keyboard.bottomAnchor constraintEqualToAnchor:view.bottomAnchor],
    ]];
}

void ios_keyboard_hide(void)
{
    [keyboard removeFromSuperview];
    keyboard = nil;
}

bool ios_keyboard_shown(void)
{
    return keyboard != nil;
}
