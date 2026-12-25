// The start-up settings window
// (log 907). The original tomb4.exe opens its setup dialog
// when Ctrl is held at launch; so does this one - or with T4P_SETUP=1, which
// `./run_trle.sh --setup <game>` sets. It edits the config.ini keys the engine
// already reads (LoadSettings runs after it), so the dialog adds no setting of
// its own - except the narration font for THIS game (log 963), config.ini's
// [game:<game_user_dir_name>] `narration_font`, and the place of FFmpeg (after log 1269),
// [tomb4] `ffmpeg_path`: only this window writes those two.

#include "setup_dialog.h"
#include "video_player.h"

extern bool platform_setup_requested;   // specific/platform.cpp: the argument SETUP (log 1282)

#import <Cocoa/Cocoa.h>
#include <SDL.h>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <utility>

// specific/registry.cpp (config.ini through SimpleIni).
bool OpenRegistry(const char *section_key);
bool OpenGameRegistry(const char *game_dir_name);
void CloseRegistry();
void REG_DeleteKey(char *SubKeyName);
void REG_WriteLong(char *SubKeyName, uint32_t value);
void REG_WriteBool(char *SubKeyName, bool value);
bool REG_ReadLong(char *SubKeyName, uint32_t &value, uint32_t defaultValue);
bool REG_ReadBool(char *SubKeyName, bool &value, bool defaultValue);
void REG_WriteString(char *SubKeyName, char *string, int32_t length);
bool REG_ReadString(char *SubKeyName, char *value, int32_t length, char *defaultValue);

static NSTextField *SetupLabel(NSString *text) {
	NSTextField *label = [NSTextField labelWithString:text];
	label.alignment = NSTextAlignmentRight;
	return label;
}

// Which FFmpeg plays the videos: a pop-up with "Automatic (<the one found>)", the program the player chose, if
// any, and "Choose..."; under it a line that says whether the choice works.
@interface T4PFFmpegChoice : NSObject
@property(strong) NSPopUpButton *popup;
@property(strong) NSTextField *note;
@property(copy) NSString *chosen;   // [tomb4] ffmpeg_path, or nil
@property BOOL useChosen;
@end

@implementation T4PFFmpegChoice

- (instancetype)initWithSetting:(const char *)setting {
	if ((self = [super init])) {
		self.popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
		self.popup.target = self;
		self.popup.action = @selector(picked:);
		// A long path is shortened in its middle: its beginning and the program's name tell the most.
		((NSPopUpButtonCell *)self.popup.cell).lineBreakMode = NSLineBreakByTruncatingMiddle;
		[self.popup.widthAnchor constraintLessThanOrEqualToConstant:380].active = YES;
		self.note = [NSTextField wrappingLabelWithString:@""];
		self.note.font = [NSFont systemFontOfSize:[NSFont smallSystemFontSize]];
		self.note.preferredMaxLayoutWidth = 360;
		// Room for its longest text: the window does not grow while it is open.
		[self.note.widthAnchor constraintEqualToConstant:360].active = YES;
		[self.note.heightAnchor constraintEqualToConstant:44].active = YES;
		self.chosen = setting[0] ? [NSString stringWithUTF8String:setting] : nil;
		self.useChosen = self.chosen != nil;
		[self show];
		[self explain];
	}
	return self;
}

// The pop-up's entries: tag 0 automatic, 1 the chosen one, 2 the file panel.
- (void)show {
	const std::string found = T4PFFmpegAutomatic();
	NSMenu *menu = self.popup.menu;
	[menu removeAllItems];
	NSString *automatic = found.empty() ? @"Automatic (none found)" : [NSString stringWithFormat:@"Automatic (%s)", found.c_str()];
	[menu addItemWithTitle:automatic action:nil keyEquivalent:@""].tag = 0;
	if (self.chosen)
		[menu addItemWithTitle:self.chosen action:nil keyEquivalent:@""].tag = 1;
	[menu addItem:[NSMenuItem separatorItem]];
	[menu addItemWithTitle:@"Choose\u2026" action:nil keyEquivalent:@""].tag = 2;
	[self.popup selectItemWithTag:self.useChosen ? 1 : 0];
}

- (void)explain {
	if (self.useChosen && T4PFFmpegNamedBy(self.chosen.UTF8String).empty())
		self.note.stringValue = @"There is no FFmpeg at this place. The game then looks for one itself, as with \"Automatic\".";
	else if (!self.useChosen && T4PFFmpegAutomatic().empty())
		self.note.stringValue = @"Some custom levels show videos, which need the free program FFmpeg. To install it, enter "
		                        @"\"brew install ffmpeg\" in the Terminal. Or choose the program here.";
	else
		self.note.stringValue = @"Some custom levels show videos. FFmpeg plays them.";
}

- (void)picked:(id)sender {
	(void)sender;
	if (self.popup.selectedTag != 2) {
		self.useChosen = self.popup.selectedTag == 1;
		[self explain];
		return;
	}
	[self.popup selectItemWithTag:self.useChosen ? 1 : 0];

	NSOpenPanel *panel = [NSOpenPanel openPanel];
	panel.message = @"Choose the program \"ffmpeg\"";
	panel.prompt = @"Choose";
	panel.showsHiddenFiles = YES;   // /opt and /usr are hidden in the Finder
	panel.resolvesAliases = NO;     // Homebrew's link stays the same when FFmpeg is upgraded, what it points to does not
	if (self.chosen)
		panel.directoryURL = [NSURL fileURLWithPath:self.chosen.stringByDeletingLastPathComponent isDirectory:YES];
	if ([panel runModal] == NSModalResponseOK && panel.URL)
		[self take:panel.URL.path];
}

// A program is taken if it answers as FFmpeg does; if not, the choice stays as it was.
- (void)take:(NSString *)path {
	const std::string program = path.fileSystemRepresentation, found = T4PFFmpegAutomatic();
	const std::string version = T4PFFmpegNamedBy(program) == program ? T4PFFmpegVersion(program) : "";
	if (version.empty()) {
		self.note.stringValue = [NSString stringWithFormat:@"\"%@\" was not taken: it does not answer as FFmpeg does. If macOS "
		                                                   @"blocked it, allow it in System Settings > Privacy & Security.",
		                                                   path.lastPathComponent];
		return;
	}
	// The same file as the one found: its path there, for the reason above.
	const bool same = !found.empty() && [path.stringByResolvingSymlinksInPath
		isEqualToString:[NSString stringWithUTF8String:found.c_str()].stringByResolvingSymlinksInPath];
	self.chosen = same ? [NSString stringWithUTF8String:found.c_str()] : path;
	self.useChosen = YES;
	[self show];
	self.note.stringValue = [NSString stringWithFormat:@"This is FFmpeg %s. It will play the videos that some custom levels show.",
	                                                   version.c_str()];
}

// Into the open [tomb4] section.
- (void)write {
	if (self.useChosen)
		REG_WriteString((char *)"ffmpeg_path", (char *)self.chosen.UTF8String, 0);
	else
		REG_DeleteKey((char *)"ffmpeg_path");
}

@end

bool T4PVideosWithoutFFmpeg() {
	bool show = true;
	OpenRegistry("tomb4");
	REG_ReadBool((char *)"ffmpeg_message", show, true);
	CloseRegistry();
	if (!show)
		return true;

	SDL_InitSubSystem(SDL_INIT_VIDEO);
	bool play = true, again = true;

	@autoreleasepool {
		[NSApplication sharedApplication];
		[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
		[NSApp activateIgnoringOtherApps:YES];

		NSAlert *alert = [[NSAlert alloc] init];
		alert.messageText = @"This game has videos, but FFmpeg was not found";
		alert.informativeText = @"Tomb4Ever needs the free program FFmpeg to play videos. Without it the game runs as usual, "
		                        @"and its videos are skipped.\n\n"
		                        @"To install it, open the Terminal and enter:\n\n"
		                        @"brew install ffmpeg\n\n"
		                        @"This needs Homebrew (https://brew.sh). Then start the game again. If you have FFmpeg in "
		                        @"another place, hold Ctrl while the game starts and choose it in the settings window. "
		                        @"README.txt says more.";
		[alert addButtonWithTitle:@"Play without videos"];
		[alert addButtonWithTitle:@"Quit"];
		alert.showsSuppressionButton = YES;
		alert.suppressionButton.title = @"Do not show this message again";

		// T4P_DEBUG_FFMPEG_MESSAGE="play", "never" (ticks the box first) or "quit": after two seconds print the
		// window's texts and press the real button, for a test without a mouse. Read once, so plain getenv.
		if (const char *answer = getenv("T4P_DEBUG_FFMPEG_MESSAGE")) {
			const bool quit = strcmp(answer, "quit") == 0, never = strcmp(answer, "never") == 0;
			NSTimer *timer = [NSTimer timerWithTimeInterval:2.0 repeats:NO block:^(NSTimer *fired) {
				(void)fired;
				fprintf(stderr, "FFMPEG_MESSAGE: \"%s\" | \"%s\" | [%s] [%s] | box \"%s\"\n", alert.messageText.UTF8String,
				        alert.informativeText.UTF8String, alert.buttons[0].title.UTF8String, alert.buttons[1].title.UTF8String,
				        alert.suppressionButton.title.UTF8String);
				fflush(stderr);
				if (never)
					[alert.suppressionButton performClick:nil];
				[alert.buttons[quit ? 1 : 0] performClick:nil];
			}];
			[[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
		}

		play = [alert runModal] == NSAlertFirstButtonReturn;
		again = alert.suppressionButton.state != NSControlStateValueOn;
	}

	if (!again) {
		OpenRegistry("tomb4");
		REG_WriteBool((char *)"ffmpeg_message", false);
		CloseRegistry();
	}
	return play;
}

bool T4PSetupDialogIfRequested(int32_t default_width, int32_t default_height, const char *game_dir_name) {
	const char *env = getenv("T4P_SETUP");
	const bool ctrl_held = ([NSEvent modifierFlags] & NSEventModifierFlagControl) != 0;

	// The argument SETUP asks too (log 1282).
	if (!(env && *env && *env != '0') && !ctrl_held && !platform_setup_requested)
		return true;

	// SDL's own NSApplication must be the one that exists, so initialise its
	// video before AppKit is touched (SDLCreateWindow's later init only counts up).
	SDL_InitSubSystem(SDL_INIT_VIDEO);

	uint32_t width, height, narration, narration_game = 0;
	bool windowed, filter, bump, volumetric;
	char ffmpeg_path[1024] = {};

	OpenRegistry("System");
	REG_ReadLong((char *)"VideoWidth", width, (uint32_t)default_width);
	REG_ReadLong((char *)"VideoHeight", height, (uint32_t)default_height);
	REG_ReadBool((char *)"Window", windowed, true);
	REG_ReadBool((char *)"Filter", filter, true);
	REG_ReadBool((char *)"BumpMapping", bump, true);
	REG_ReadBool((char *)"Volumetric", volumetric, true);
	CloseRegistry();
	OpenRegistry("tomb4");
	REG_ReadLong((char *)"narration_font", narration, 1);
	REG_ReadString((char *)"ffmpeg_path", ffmpeg_path, sizeof(ffmpeg_path) - 1, (char *)"");
	CloseRegistry();
	if (game_dir_name) {
		OpenGameRegistry(game_dir_name);
		REG_ReadLong((char *)"narration_font", narration_game, 0);
		CloseRegistry();
	}

	bool play = true;

	@autoreleasepool {
		[NSApplication sharedApplication];
		[NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
		[NSApp activateIgnoringOtherApps:YES];

		// Resolutions: the main display's modes in pixels, largest first, and
		// the configured one even if the display does not list it.
		std::set<std::pair<uint32_t, uint32_t>> modes;
		modes.insert({width, height});
		if (CFArrayRef list = CGDisplayCopyAllDisplayModes(CGMainDisplayID(), NULL)) {
			for (CFIndex i = 0; i < CFArrayGetCount(list); i++) {
				CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(list, i);
				size_t w = CGDisplayModeGetPixelWidth(m), h = CGDisplayModeGetPixelHeight(m);
				if (w >= 640 && h >= 480)
					modes.insert({(uint32_t)w, (uint32_t)h});
			}
			CFRelease(list);
		}

		NSPopUpButton *resolution = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
		for (auto it = modes.rbegin(); it != modes.rend(); ++it) {
			[resolution addItemWithTitle:[NSString stringWithFormat:@"%u x %u", it->first, it->second]];
			resolution.lastItem.tag = (NSInteger)(((uint64_t)it->first << 16) | it->second);
			if (it->first == width && it->second == height)
				[resolution selectItem:resolution.lastItem];
		}

		NSPopUpButton *display = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
		[display addItemsWithTitles:@[ @"In a window", @"Full screen (the display's own resolution)" ]];
		[display selectItemAtIndex:windowed ? 0 : 1];

		NSButton *filter_box = [NSButton checkboxWithTitle:@"Bilinear texture filtering" target:nil action:nil];
		filter_box.state = filter ? NSControlStateValueOn : NSControlStateValueOff;
		NSButton *bump_box = [NSButton checkboxWithTitle:@"Bump mapping" target:nil action:nil];
		bump_box.state = bump ? NSControlStateValueOn : NSControlStateValueOff;
		NSButton *volumetric_box = [NSButton checkboxWithTitle:@"Volumetric FX" target:nil action:nil];
		volumetric_box.state = volumetric ? NSControlStateValueOn : NSControlStateValueOff;
		NSTextField *volumetric_note = [NSTextField wrappingLabelWithString:
			@"Some games decide this themselves, as their original programs do: The Quest of Gold (always off), "
			@"Tomb Raider Redux and Himalayan Mysteries (per level), and games whose settings file asks for "
			@"distance fog (Plain of Jars)."];
		volumetric_note.font = [NSFont systemFontOfSize:[NSFont smallSystemFontSize]];
		volumetric_note.preferredMaxLayoutWidth = 360;

		NSPopUpButton *text = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
		[text addItemsWithTitles:@[ @"Automatic (the game's own font where it ships one)", @"The game's own font",
		                            @"Smooth TrueType" ]];
		[text selectItemAtIndex:(narration >= 1 && narration <= 3) ? narration - 1 : 0];

		// The same choice for this game alone (log 963). Item index = the stored value; 0 = no
		// choice of its own, the line above applies.
		NSPopUpButton *text_game = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
		[text_game addItemsWithTitles:@[ @"As for every game", @"Automatic (the game's own font where it ships one)",
		                                 @"The game's own font", @"Smooth TrueType" ]];
		[text_game selectItemAtIndex:(narration_game <= 3) ? narration_game : 0];

		NSMutableArray *rows = [NSMutableArray arrayWithArray:@[
			@[ SetupLabel(@"Resolution:"), resolution ],
			@[ SetupLabel(@"Display:"), display ],
			@[ SetupLabel(@"Graphics:"), filter_box ],
			@[ [NSGridCell emptyContentView], bump_box ],
			@[ [NSGridCell emptyContentView], volumetric_box ],
			@[ [NSGridCell emptyContentView], volumetric_note ],
			@[ SetupLabel(@"Narration and notes:"), text ],
		]];
		if (game_dir_name)
			[rows addObject:@[ SetupLabel(@"In this game:"), text_game ]];
		T4PFFmpegChoice *ffmpeg = [[T4PFFmpegChoice alloc] initWithSetting:ffmpeg_path];
		[rows addObject:@[ SetupLabel(@"FFmpeg for videos:"), ffmpeg.popup ]];
		[rows addObject:@[ [NSGridCell emptyContentView], ffmpeg.note ]];
		NSGridView *grid = [NSGridView gridViewWithViews:rows];
		grid.rowSpacing = 8;
		grid.columnSpacing = 10;
		[grid setFrameSize:grid.fittingSize];

		NSAlert *alert = [[NSAlert alloc] init];
		alert.messageText = @"Tomb4Ever setup";
		alert.informativeText = game_dir_name
			? [NSString stringWithFormat:@"Saved to config.ini. \"In this game\" applies to %s only, everything "
			                             @"else to every game. Hold Ctrl while starting a game, or use "
			                             @"./run_trle.sh --setup, to open this window again.", game_dir_name]
			: @"Saved to config.ini; applies to every game. Hold Ctrl while starting a game, "
			  @"or use ./run_trle.sh --setup, to open this window again.";
		alert.accessoryView = grid;
		[alert addButtonWithTitle:@"Play"];
		[alert addButtonWithTitle:@"Quit"];

		// T4P_DEBUG_SETUP_ANSWER="<every game>,<this game>" (log 963): after two seconds print
		// what the window shows (SETUP_WINDOW: lines - each row's label and value, the text
		// above the buttons), pick those items (the stored values: 1-3, and 0-3 for this game)
		// and press Play; "quit" presses Quit. After a second comma the FFmpeg row: "auto", "mine"
		// (the stored path), "panel" (opens the file panel and cancels it: it marks no file by itself,
		// so its button cannot be tried) or the path the panel would give. Drives the real buttons, for a test without a
		// mouse (`screencapture -l` of this window failed here, and AppKit's controls do not
		// draw into an in-process snapshot). Read once, so plain getenv.
		if (const char *answer = getenv("T4P_DEBUG_SETUP_ANSWER")) {
			int every = -1, game = -1;
			const bool quit = strncmp(answer, "quit", 4) == 0;
			const char *comma = strchr(answer, ',');
			comma = comma ? strchr(comma + 1, ',') : NULL;
			const std::string video = comma ? comma + 1 : "";
			sscanf(answer, "%d,%d", &every, &game);
			NSTimer *timer = [NSTimer timerWithTimeInterval:2.0 repeats:NO block:^(NSTimer *fired) {
				(void)fired;
				fprintf(stderr, "SETUP_WINDOW: title \"%s\" | text \"%s\"\n", alert.messageText.UTF8String,
				        alert.informativeText.UTF8String);
				for (NSInteger r = 0; r < grid.numberOfRows; r++) {
					NSMutableString *line = [NSMutableString string];
					for (NSInteger c = 0; c < grid.numberOfColumns; c++) {
						NSView *v = [grid cellAtColumnIndex:c rowIndex:r].contentView;
						if ([v isKindOfClass:[NSPopUpButton class]])
							[line appendFormat:@"[%@ v] ", ((NSPopUpButton *)v).titleOfSelectedItem];
						else if ([v isKindOfClass:[NSButton class]])
							[line appendFormat:@"[%@] %@ ", ((NSButton *)v).state == NSControlStateValueOn ? @"x" : @" ",
							                    ((NSButton *)v).title];
						else if ([v isKindOfClass:[NSTextField class]])
							[line appendFormat:@"%@ ", ((NSTextField *)v).stringValue];
					}
					fprintf(stderr, "SETUP_WINDOW: row %ld: %s\n", (long)r, line.UTF8String);
				}
				if (!video.empty()) {
					if (video == "auto" || video == "mine" || video == "panel") {
						if (video == "panel") {
							NSTimer *hand = [NSTimer timerWithTimeInterval:2.0 repeats:NO block:^(NSTimer *t) {
								(void)t;
								NSWindow *top = NSApp.modalWindow;
								fprintf(stderr, "SETUP_WINDOW: on top: %s \"%s\" at %s\n", NSStringFromClass([top class]).UTF8String,
								        [top isKindOfClass:[NSOpenPanel class]] ? ((NSOpenPanel *)top).message.UTF8String : "",
								        [top isKindOfClass:[NSOpenPanel class]] ? ((NSOpenPanel *)top).directoryURL.path.UTF8String : "");
								if ([top isKindOfClass:[NSOpenPanel class]])
									[(NSOpenPanel *)top cancel:nil];
							}];
							[[NSRunLoop currentRunLoop] addTimer:hand forMode:NSRunLoopCommonModes];
						}
						[ffmpeg.popup selectItemWithTag:video == "auto" ? 0 : video == "mine" ? 1 : 2];
						[ffmpeg.popup sendAction:ffmpeg.popup.action to:ffmpeg.popup.target];
					} else {
						[ffmpeg take:[NSString stringWithUTF8String:video.c_str()]];
					}
					fprintf(stderr, "SETUP_WINDOW: FFmpeg now [%s v] %s\n", ffmpeg.popup.titleOfSelectedItem.UTF8String,
					        ffmpeg.note.stringValue.UTF8String);
				}
				const NSSize want = [ffmpeg.note.cell cellSizeForBounds:NSMakeRect(0, 0, 360, 1000)];
				[alert.window layoutIfNeeded];
				fprintf(stderr, "SETUP_WINDOW: window %.0f x %.0f, grid %.0f x %.0f, pop-up ends at %.0f, note wants %.0f of %.0f high\n",
				        alert.window.frame.size.width, alert.window.frame.size.height, grid.frame.size.width, grid.frame.size.height,
				        NSMaxX([ffmpeg.popup convertRect:ffmpeg.popup.bounds toView:grid]), want.height, ffmpeg.note.frame.size.height);
				fflush(stderr);
				if (every >= 1 && every <= 3)
					[text selectItemAtIndex:every - 1];
				if (game >= 0 && game <= 3)
					[text_game selectItemAtIndex:game];
				[alert.buttons[quit ? 1 : 0] performClick:nil];
			}];
			[[NSRunLoop currentRunLoop] addTimer:timer forMode:NSRunLoopCommonModes];
		}

		if ([alert runModal] == NSAlertFirstButtonReturn) {
			const uint64_t tag = (uint64_t)resolution.selectedItem.tag;
			OpenRegistry("System");
			REG_WriteLong((char *)"VideoWidth", (uint32_t)(tag >> 16));
			REG_WriteLong((char *)"VideoHeight", (uint32_t)(tag & 0xFFFF));
			REG_WriteBool((char *)"Window", display.indexOfSelectedItem == 0);
			REG_WriteBool((char *)"Filter", filter_box.state == NSControlStateValueOn);
			REG_WriteBool((char *)"BumpMapping", bump_box.state == NSControlStateValueOn);
			REG_WriteBool((char *)"Volumetric", volumetric_box.state == NSControlStateValueOn);
			CloseRegistry();
			OpenRegistry("tomb4");
			REG_WriteLong((char *)"narration_font", (uint32_t)text.indexOfSelectedItem + 1);
			[ffmpeg write];
			CloseRegistry();
			if (game_dir_name) {
				OpenGameRegistry(game_dir_name);
				if (text_game.indexOfSelectedItem > 0)
					REG_WriteLong((char *)"narration_font", (uint32_t)text_game.indexOfSelectedItem);
				else
					REG_DeleteKey((char *)"narration_font");	// and the section, now empty
				CloseRegistry();
			}
		} else {
			play = false;
		}
	}

	return play;
}
