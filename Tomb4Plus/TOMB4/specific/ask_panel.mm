// The window in which the player asks Claude while the game stands still (log 1297; the whole of it: tomb4/ask.cpp).
// A Cocoa panel over the game's window - a real text field, with the clipboard and every keyboard's letters -, on the
// main thread, which goes on handling events and showing the game's last frame (SDLProcessEvents). It knows nothing of
// walkthroughs or of Claude Code: it shows what the game manager sends.
// Compiled with ARC (CMakeLists.txt).

#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include "../tomb4/ask.h"

void Log(uint32_t type, const char* s, ...);   // function_stubs.h; the engine's own headers stay out of Cocoa's way
extern SDL_Window* sdl_window;
extern uint16_t GlobalCounter;

// The links in an answer: "t4p-walkthrough:12", a paragraph of the walkthrough the manager sent along.
static NSString* const kParagraphScheme = @"t4p-walkthrough";
static NSString* const kFetchLink = @"t4p-fetch:";
static const CGFloat kLongestPictureSide = 1280;

// MARK: the socket

static bool LinkSend(NSData* data) {
	if (t4p_ask_socket < 0)
		return false;
	const char* at = (const char*)data.bytes;
	size_t left = data.length;
	while (left) {
		const ssize_t sent = send(t4p_ask_socket, at, left, 0);
		if (sent < 0 && errno == EINTR)
			continue;
		if (sent <= 0) {
			close(t4p_ask_socket);
			t4p_ask_socket = -1;
			return false;
		}
		at += sent;
		left -= (size_t)sent;
	}
	return true;
}

static bool LinkSay(NSDictionary* message) {
	NSMutableData* line = [[NSJSONSerialization dataWithJSONObject:message options:0 error:nil] mutableCopy];
	[line appendBytes:"\n" length:1];
	return line && LinkSend(line);
}

// What has come in, by whole lines.
static NSArray<NSDictionary*>* LinkHear() {
	static std::string waiting;
	NSMutableArray* heard = [NSMutableArray array];
	char part[16384];
	while (t4p_ask_socket >= 0) {
		const ssize_t got = recv(t4p_ask_socket, part, sizeof(part), MSG_DONTWAIT);
		if (got > 0) {
			waiting.append(part, (size_t)got);
			continue;
		}
		if (got == 0) {   // the manager has ended
			close(t4p_ask_socket);
			t4p_ask_socket = -1;
		} else if (errno == EINTR) {
			continue;
		}
		break;
	}
	for (size_t end = waiting.find('\n'); end != std::string::npos; end = waiting.find('\n')) {
		NSData* line = [NSData dataWithBytes:waiting.data() length:end];
		waiting.erase(0, end + 1);
		id message = [NSJSONSerialization JSONObjectWithData:line options:0 error:nil];
		if ([message isKindOfClass:[NSDictionary class]])
			[heard addObject:message];
	}
	return heard;
}

static NSString* Text(NSDictionary* message, NSString* key) {
	id value = message[key];
	return [value isKindOfClass:[NSString class]] ? value : @"";
}

// MARK: the picture

// The frame as a JPEG of a size that is enough to see what is there.
static NSString* PictureText(const T4PAskPause& pause) {
	if (!pause.pixels || pause.width < 16 || pause.height < 16)
		return @"";
	const double scale = MIN(1.0, kLongestPictureSide / MAX(pause.width, pause.height));
	const size_t width = (size_t)(pause.width * scale + 0.5), height = (size_t)(pause.height * scale + 0.5);
	CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	const CGBitmapInfo form = (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little;   // as in png_writer.mm
	CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, pause.pixels, (size_t)pause.width * pause.height * 4, nullptr);
	CGImageRef whole = CGImageCreate(pause.width, pause.height, 8, 32, (size_t)pause.width * 4, space, form, provider, nullptr, true,
	                                 kCGRenderingIntentDefault);
	CGContextRef canvas = CGBitmapContextCreate(nullptr, width, height, 8, 0, space, form);
	NSMutableData* jpeg = [NSMutableData data];
	if (whole && canvas) {
		CGContextSetInterpolationQuality(canvas, kCGInterpolationHigh);
		CGContextDrawImage(canvas, CGRectMake(0, 0, width, height), whole);
		CGImageRef small = CGBitmapContextCreateImage(canvas);
		CGImageDestinationRef file = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)jpeg, CFSTR("public.jpeg"), 1, nullptr);
		if (small && file) {
			CGImageDestinationAddImage(file, small, (__bridge CFDictionaryRef)@{ (__bridge NSString*)kCGImageDestinationLossyCompressionQuality : @0.8 });
			if (!CGImageDestinationFinalize(file))
				jpeg.length = 0;
		}
		if (file) CFRelease(file);
		if (small) CGImageRelease(small);
	}
	if (canvas) CGContextRelease(canvas);
	if (whole) CGImageRelease(whole);
	CGDataProviderRelease(provider);
	CGColorSpaceRelease(space);
	return [jpeg base64EncodedStringWithOptions:0];
}

// MARK: the window

@interface T4PAskTurn : NSObject
@property NSInteger number;
@property(copy) NSString* question;
@property(copy) NSString* answer;     // inline Markdown; nil until it is there
@property(copy) NSString* foot;
@property(copy) NSString* problem;
@property(copy) NSDictionary* paragraphs;
@end
@implementation T4PAskTurn
@end

// The keys a menu bar's Edit menu would give: SDL's has none.
@interface T4PAskWindow : NSPanel
@end
@implementation T4PAskWindow
- (BOOL)canBecomeKeyWindow {
	return YES;
}
// F4 again closes it.
- (void)sendEvent:(NSEvent*)event {
	if (event.type == NSEventTypeKeyDown && event.keyCode == 118 && !event.ARepeat)
		[self performClose:nil];
	else
		[super sendEvent:event];
}
- (BOOL)performKeyEquivalent:(NSEvent*)event {
	const NSEventModifierFlags held = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl);
	if (held == NSEventModifierFlagCommand) {
		NSString* key = event.charactersIgnoringModifiers.lowercaseString;
		const BOOL shift = (event.modifierFlags & NSEventModifierFlagShift) != 0;
		SEL action = [key isEqual:@"c"] ? @selector(copy:) : [key isEqual:@"v"] ? @selector(paste:) : [key isEqual:@"x"] ? @selector(cut:)
		           : [key isEqual:@"a"] ? @selector(selectAll:) : [key isEqual:@"z"] ? (shift ? NSSelectorFromString(@"redo:") : NSSelectorFromString(@"undo:"))
		           : [key isEqual:@"w"] ? @selector(performClose:) : nil;
		if (action && [NSApp sendAction:action to:nil from:self])
			return YES;
	}
	return [super performKeyEquivalent:event];
}
@end

@interface T4PAskController : NSObject <NSWindowDelegate, NSTextViewDelegate, NSTextFieldDelegate>
@property(strong) T4PAskWindow* window;
@property(strong) NSTextView* talk;
@property(strong) NSTextField* field;
@property(strong) NSButton* askButton;
@property(strong) NSStackView* offers;
@property(strong) NSPopover* popover;
@property(strong) NSMutableArray<T4PAskTurn*>* turns;
@property NSInteger level;            // the turns are about this one
@property NSInteger lastNumber;
@property NSInteger waitingFor;       // the question on its way, 0 none
@property(copy) NSString* note;       // what the manager says before a question
@property(copy) NSString* problem;
@property BOOL canFetch, fetching;
@end

@implementation T4PAskController

- (instancetype)init {
	if ((self = [super init])) {
		self.turns = [NSMutableArray array];
		[self build];
	}
	return self;
}

- (NSButton*)link:(NSString*)title action:(SEL)action {
	NSButton* button = [NSButton buttonWithTitle:title target:self action:action];
	button.bezelStyle = NSBezelStyleAccessoryBarAction;
	button.controlSize = NSControlSizeSmall;
	button.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
	return button;
}

- (void)build {
	self.window = [[T4PAskWindow alloc] initWithContentRect:NSMakeRect(0, 0, 440, 600)
	                                              styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable |
	                                                        NSWindowStyleMaskFullSizeContentView
	                                                backing:NSBackingStoreBuffered
	                                                  defer:NO];
	self.window.title = @"Ask Claude";
	self.window.titlebarAppearsTransparent = YES;
	self.window.releasedWhenClosed = NO;
	self.window.hidesOnDeactivate = NO;
	self.window.movableByWindowBackground = YES;
	self.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
	self.window.backgroundColor = [NSColor colorWithSRGBRed:0.11 green:0.11 blue:0.12 alpha:0.96];
	self.window.opaque = NO;
	self.window.minSize = NSMakeSize(340, 300);
	[self.window standardWindowButton:NSWindowMiniaturizeButton].hidden = YES;
	[self.window standardWindowButton:NSWindowZoomButton].hidden = YES;
	// Over the game in its own full-screen space too.
	self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace;
	self.window.delegate = self;

	NSScrollView* scroll = [NSTextView scrollableTextView];
	self.talk = scroll.documentView;
	self.talk.editable = NO;
	self.talk.drawsBackground = NO;
	self.talk.delegate = self;
	self.talk.textContainerInset = NSMakeSize(10, 8);
	self.talk.linkTextAttributes = @{ NSForegroundColorAttributeName : NSColor.linkColor, NSCursorAttributeName : NSCursor.pointingHandCursor };
	scroll.drawsBackground = NO;
	scroll.borderType = NSNoBorder;

	NSButton* next = [self link:@"What do I do next?" action:@selector(askOffer:)];
	NSButton* look = [self link:@"What am I looking at?" action:@selector(askOffer:)];
	self.offers = [NSStackView stackViewWithViews:@[ next, look ]];
	self.offers.spacing = 6;

	self.field = [NSTextField wrappingLabelWithString:@""];
	self.field.editable = YES;
	self.field.selectable = YES;
	self.field.bezeled = YES;
	self.field.bezelStyle = NSTextFieldRoundedBezel;
	self.field.drawsBackground = YES;
	self.field.font = [NSFont systemFontOfSize:NSFont.systemFontSize];
	self.field.placeholderString = @"A question about this place";
	self.field.maximumNumberOfLines = 5;
	self.field.delegate = self;
	[self.field setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
	[self.field setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];

	self.askButton = [NSButton buttonWithTitle:@"Ask" target:self action:@selector(askOrStop:)];
	NSStackView* row = [NSStackView stackViewWithViews:@[ self.field, self.askButton ]];
	row.alignment = NSLayoutAttributeBottom;
	row.spacing = 8;

	NSTextField* warning = [NSTextField wrappingLabelWithString:@"Claude can be wrong. A picture of the game goes along with a question."];
	warning.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
	warning.textColor = NSColor.secondaryLabelColor;
	[warning setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
	NSButton* back = [NSButton buttonWithTitle:@"Back to the Game" target:self action:@selector(leave:)];
	[back setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
	NSStackView* foot = [NSStackView stackViewWithViews:@[ warning, back ]];
	foot.spacing = 12;

	NSView* all = self.window.contentView;
	for (NSView* view in @[ scroll, self.offers, row, foot ]) {
		view.translatesAutoresizingMaskIntoConstraints = NO;
		[all addSubview:view];
		[view.leadingAnchor constraintEqualToAnchor:all.leadingAnchor constant:view == scroll ? 4 : 14].active = YES;
		NSLayoutConstraint* end = [view.trailingAnchor constraintEqualToAnchor:all.trailingAnchor constant:view == scroll ? -4 : -14];
		if (view == self.offers)
			end = [view.trailingAnchor constraintLessThanOrEqualToAnchor:all.trailingAnchor constant:-14];
		end.active = YES;
	}
	[NSLayoutConstraint activateConstraints:@[
		[scroll.topAnchor constraintEqualToAnchor:all.topAnchor constant:30],
		[self.offers.topAnchor constraintEqualToAnchor:scroll.bottomAnchor constant:8],
		[row.topAnchor constraintEqualToAnchor:self.offers.bottomAnchor constant:8],
		[foot.topAnchor constraintEqualToAnchor:row.bottomAnchor constant:12],
		[foot.bottomAnchor constraintEqualToAnchor:all.bottomAnchor constant:-14],
	]];
}

- (NSWindow*)game {
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	return SDL_GetWindowWMInfo(sdl_window, &info) ? info.info.cocoa.window : nil;
}

- (BOOL)isOpen {
	return self.window.visible;
}

- (void)open {
	T4PAskPause& pause = t4p_ask_pause;
	if (self.level != pause.level) {
		[self.turns removeAllObjects];
		self.waitingFor = 0;
		self.level = pause.level;
	}
	self.note = nil;
	self.problem = nil;
	self.canFetch = self.fetching = NO;

	NSMutableData* line = [NSMutableData data];
	const std::string head = "{\"open\":1,\"level\":" + std::to_string(pause.level) + ",\"facts\":" + pause.facts + ",\"picture\":\"";
	[line appendBytes:head.data() length:head.size()];
	[line appendData:[PictureText(pause) dataUsingEncoding:NSASCIIStringEncoding]];
	[line appendBytes:"\"}\n" length:3];
	if (!LinkSend(line))
		[self linkIsDown];

	NSWindow* game = [self game];
	const NSRect over = game ? [game contentRectForFrameRect:game.frame] : NSScreen.mainScreen.visibleFrame;
	const CGFloat margin = 20;
	const CGFloat width = MIN(MAX(over.size.width * 0.38, 400), MIN(520, MAX(340, over.size.width - 2 * margin)));
	const CGFloat height = MIN(MAX(over.size.height * 0.75, 420), MAX(300, over.size.height - 2 * margin));
	[self.window setFrame:NSMakeRect(NSMaxX(over) - width - margin, NSMidY(over) - height / 2, width, height) display:NO];
	if (game)
		[game addChildWindow:self.window ordered:NSWindowAbove];
	[self.window makeKeyAndOrderFront:nil];
	[self show];
	[self.window makeFirstResponder:self.field];
}

- (void)leave:(id)sender {
	(void)sender;
	if (!self.isOpen)
		return;
	[self.popover close];
	NSWindow* game = [self game];
	[game removeChildWindow:self.window];
	[self.window orderOut:nil];
	LinkSay(@{ @"close" : @1 });
	if (NSApp.active)
		[game makeKeyAndOrderFront:nil];
	t4p_ask_state.store(T4P_ASK_CLOSED);
}

- (BOOL)windowShouldClose:(NSWindow*)sender {
	(void)sender;
	[self leave:nil];
	return NO;
}

- (void)linkIsDown {
	self.problem = @"The Tomb4Ever app has been closed. To ask Claude, start the game from the app again.";
	self.waitingFor = 0;
	for (T4PAskTurn* turn in self.turns)
		if (!turn.answer && !turn.problem)
			turn.problem = @"No answer has come.";
}

// MARK: asking

- (void)askOffer:(NSButton*)sender {
	[self ask:sender.title];
}

- (void)askOrStop:(id)sender {
	(void)sender;
	if (self.waitingFor)
		LinkSay(@{ @"stop" : @(self.waitingFor) });
	else
		[self ask:self.field.stringValue];
}

- (void)ask:(NSString*)text {
	NSString* question = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
	if (!question.length || self.waitingFor || self.problem)
		return;
	T4PAskTurn* turn = [[T4PAskTurn alloc] init];
	turn.number = ++self.lastNumber;
	turn.question = question;
	[self.turns addObject:turn];
	self.waitingFor = turn.number;
	self.field.stringValue = @"";
	if (!LinkSay(@{ @"ask" : @(turn.number), @"question" : question }))
		[self linkIsDown];
	[self show];
}

- (BOOL)control:(NSControl*)control textView:(NSTextView*)text doCommandBySelector:(SEL)command {
	(void)control;
	(void)text;
	if (command == @selector(insertNewline:)) {
		[self ask:self.field.stringValue];
		return YES;
	}
	if (command == @selector(cancelOperation:)) {
		[self leave:nil];
		return YES;
	}
	return NO;
}

// Esc with the talk selected instead of the field.
- (BOOL)textView:(NSTextView*)text doCommandBySelector:(SEL)command {
	(void)text;
	if (command != @selector(cancelOperation:))
		return NO;
	[self leave:nil];
	return YES;
}

- (void)controlTextDidChange:(NSNotification*)change {
	(void)change;
	[self showControls];
}

- (void)hear:(NSDictionary*)message {
	const NSInteger number = [message[@"answer"] ?: message[@"problem"] ?: message[@"stopped"] isKindOfClass:[NSNumber class]]
		? [(NSNumber*)(message[@"answer"] ?: message[@"problem"] ?: message[@"stopped"]) integerValue] : 0;
	if (message[@"state"]) {
		self.note = Text(message, @"note");
		self.problem = Text(message, @"problem").length ? Text(message, @"problem") : nil;
		self.canFetch = [message[@"fetch"] isEqual:@YES];
		self.fetching = NO;
	} else if (number) {
		if (self.waitingFor == number)
			self.waitingFor = 0;
		for (T4PAskTurn* turn in [self.turns copy]) {
			if (turn.number != number)
				continue;
			if (message[@"answer"]) {
				turn.answer = Text(message, @"text");
				turn.foot = Text(message, @"foot");
				turn.paragraphs = [message[@"paragraphs"] isKindOfClass:[NSDictionary class]] ? message[@"paragraphs"] : @{};
			} else if (message[@"problem"]) {
				turn.problem = Text(message, @"text");
			} else {
				// Stopped: as if it had not been asked, the question back in the field.
				[self.turns removeObject:turn];
				if (!self.field.stringValue.length)
					self.field.stringValue = turn.question;
			}
		}
	}
	[self show];
}

// MARK: showing

static NSAttributedString* Styled(NSString* text, NSFont* font, NSColor* color, CGFloat after) {
	NSMutableParagraphStyle* style = [[NSMutableParagraphStyle alloc] init];
	style.paragraphSpacing = after;
	style.lineSpacing = 1.5;
	return [[NSAttributedString alloc] initWithString:[text stringByAppendingString:@"\n"]
	                                       attributes:@{ NSFontAttributeName : font, NSForegroundColorAttributeName : color, NSParagraphStyleAttributeName : style }];
}

// An answer: bold and italic words as Markdown marks them, a paragraph's number as a link.
static NSAttributedString* StyledAnswer(NSString* markdown) {
	while ([markdown containsString:@"\n\n"])   // the space between paragraphs is the style's
		markdown = [markdown stringByReplacingOccurrencesOfString:@"\n\n" withString:@"\n"];
	NSAttributedStringMarkdownParsingOptions* options = [[NSAttributedStringMarkdownParsingOptions alloc] init];
	options.interpretedSyntax = NSAttributedStringMarkdownInterpretedSyntaxInlineOnlyPreservingWhitespace;
	NSAttributedString* read = [[NSAttributedString alloc] initWithMarkdownString:markdown options:options baseURL:nil error:nil]
		?: [[NSAttributedString alloc] initWithString:markdown];
	NSFont* plain = [NSFont systemFontOfSize:NSFont.systemFontSize + 1];
	NSMutableAttributedString* out = [Styled(read.string, plain, NSColor.labelColor, 7) mutableCopy];
	[read enumerateAttributesInRange:NSMakeRange(0, read.length)
	                         options:0
	                      usingBlock:^(NSDictionary<NSAttributedStringKey, id>* marks, NSRange range, BOOL* stop) {
		(void)stop;
		const NSUInteger intent = [marks[NSInlinePresentationIntentAttributeName] unsignedIntegerValue];
		NSFontTraitMask traits = 0;
		if (intent & NSInlinePresentationIntentStronglyEmphasized) traits |= NSBoldFontMask;
		if (intent & NSInlinePresentationIntentEmphasized) traits |= NSItalicFontMask;
		if (traits)
			[out addAttribute:NSFontAttributeName value:[NSFontManager.sharedFontManager convertFont:plain toHaveTrait:traits] range:range];
		// Only our own links are followed: an answer has no business sending the player elsewhere.
		NSURL* link = marks[NSLinkAttributeName];
		if ([link isKindOfClass:[NSURL class]] && [link.scheme isEqual:kParagraphScheme])
			[out addAttribute:NSLinkAttributeName value:link range:range];
	}];
	return out;
}

- (void)showControls {
	const BOOL waiting = self.waitingFor != 0, able = self.problem == nil;
	self.askButton.title = waiting ? @"Stop" : @"Ask";
	self.askButton.enabled = waiting || (able && [self.field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length);
	self.field.editable = able;
	for (NSButton* offer in self.offers.views)
		offer.enabled = able && !waiting;
}

- (void)show {
	NSFont* plain = [NSFont systemFontOfSize:NSFont.systemFontSize], *small = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
	NSMutableAttributedString* all = [[NSMutableAttributedString alloc] init];
	NSUInteger last = 0;
	if (self.problem)
		[all appendAttributedString:Styled(self.problem, plain, NSColor.systemOrangeColor, 10)];
	else if (!self.turns.count)
		[all appendAttributedString:Styled(@"The game waits. Ask about the place you are in, a door that will not open, or what you see.", plain, NSColor.secondaryLabelColor, 10)];
	if (self.note.length && !self.problem) {
		[all appendAttributedString:Styled(self.note, small, NSColor.secondaryLabelColor, self.canFetch ? 2 : 10)];
		if (self.canFetch) {
			NSMutableAttributedString* fetch = [Styled(self.fetching ? @"Getting it…" : @"Get It from trle.net", small, NSColor.secondaryLabelColor, 10) mutableCopy];
			if (!self.fetching)
				[fetch addAttribute:NSLinkAttributeName value:[NSURL URLWithString:kFetchLink] range:NSMakeRange(0, fetch.length - 1)];
			[all appendAttributedString:fetch];
		}
	}
	for (T4PAskTurn* turn in self.turns) {
		last = all.length;
		[all appendAttributedString:Styled(turn.question, [NSFont boldSystemFontOfSize:NSFont.systemFontSize + 1], NSColor.labelColor, 4)];
		if (turn.answer) {
			[all appendAttributedString:StyledAnswer(turn.answer)];
			[all appendAttributedString:Styled(turn.foot, small, NSColor.tertiaryLabelColor, 16)];
		} else if (turn.problem) {
			[all appendAttributedString:Styled(turn.problem, plain, NSColor.systemOrangeColor, 16)];
		} else {
			[all appendAttributedString:Styled(@"Claude is thinking…", plain, NSColor.secondaryLabelColor, 16)];
		}
	}
	[self.popover close];
	[self.talk.textStorage setAttributedString:all];
	[self showControls];
	// The newest question at the top, its answer below it.
	[self.window layoutIfNeeded];
	[self.talk.layoutManager ensureLayoutForTextContainer:self.talk.textContainer];
	if (self.turns.count) {
		[self.talk scrollRangeToVisible:NSMakeRange(all.length, 0)];
		[self.talk scrollRangeToVisible:NSMakeRange(last, 1)];
	}
}

- (BOOL)textView:(NSTextView*)text clickedOnLink:(id)link atIndex:(NSUInteger)at {
	NSURL* url = [link isKindOfClass:[NSURL class]] ? link : nil;
	if ([url.absoluteString isEqual:kFetchLink]) {
		self.fetching = LinkSay(@{ @"fetch" : @1 });
		[self show];
		return YES;
	}
	if (![url.scheme isEqual:kParagraphScheme])
		return YES;
	// Which answer the link stands in: the one whose paragraphs have the number, the newest first.
	NSString* number = [url.absoluteString substringFromIndex:kParagraphScheme.length + 1], *paragraph = nil;
	for (T4PAskTurn* turn in self.turns.reverseObjectEnumerator)
		if ((paragraph = [turn.paragraphs[number] isKindOfClass:[NSString class]] ? turn.paragraphs[number] : nil))
			break;
	if (paragraph)
		[self showParagraph:paragraph at:at in:text];
	return YES;
}

- (void)showParagraph:(NSString*)paragraph at:(NSUInteger)at in:(NSTextView*)text {
	NSTextField* label = [NSTextField wrappingLabelWithString:paragraph];
	label.selectable = NO;
	label.preferredMaxLayoutWidth = 340;
	NSTextField* title = [NSTextField labelWithString:@"From the walkthrough"];
	title.font = [NSFont boldSystemFontOfSize:NSFont.smallSystemFontSize];
	title.textColor = NSColor.secondaryLabelColor;
	NSStackView* both = [NSStackView stackViewWithViews:@[ title, label ]];
	both.orientation = NSUserInterfaceLayoutOrientationVertical;
	both.alignment = NSLayoutAttributeLeading;
	both.edgeInsets = NSEdgeInsetsMake(12, 14, 12, 14);
	NSViewController* holder = [[NSViewController alloc] init];
	holder.view = both;
	self.popover = [[NSPopover alloc] init];
	self.popover.behavior = NSPopoverBehaviorTransient;
	self.popover.animates = NO;
	self.popover.contentViewController = holder;
	const NSRange glyphs = [text.layoutManager glyphRangeForCharacterRange:NSMakeRange(at, 1) actualCharacterRange:nil];
	NSRect place = [text.layoutManager boundingRectForGlyphRange:glyphs inTextContainer:text.textContainer];
	place = NSOffsetRect(place, text.textContainerOrigin.x, text.textContainerOrigin.y);
	[self.popover showRelativeToRect:place ofView:text preferredEdge:NSRectEdgeMinX];
}

@end

// MARK: the main thread's rounds

static T4PAskController* controller = nil;

// A picture of the window's inside, for a test: AppKit draws it into a bitmap.
static void TestPicture(int32_t number) {
	const char* folder = getenv("T4P_DEBUG_ASK_SHOTS");
	if (!folder)
		return;
	NSView* view = controller.window.contentView.superview ?: controller.window.contentView;
	NSBitmapImageRep* rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
	[view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
	NSString* path = [NSString stringWithFormat:@"%s/ask_%d.png", folder, number];
	[[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
}

// T4P_DEBUG_ASK_KEYS=1: F4, the questions' letters, Return and Esc come as key events, by the way a real key takes.
// They reach the program only while it is the active one.
static bool TestKeys() {
	static const bool on = getenv("T4P_DEBUG_ASK_KEYS") != nullptr;
	return on;
}

static void TestPress(NSString* letter, unsigned short key) {
	NSWindow* window = NSApp.keyWindow;
	for (NSEventType kind : { NSEventTypeKeyDown, NSEventTypeKeyUp })
		[NSApp postEvent:[NSEvent keyEventWithType:kind location:NSZeroPoint modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime + (kind == NSEventTypeKeyUp ? 0.05 : 0)
		                              windowNumber:window.windowNumber context:nil characters:letter charactersIgnoringModifiers:letter isARepeat:NO keyCode:key]
		         atStart:NO];
}

// The game's key: down for a tenth of a second, or a frame of the game may not see it.
static void TestOpen() {
	static int32_t step = 0;
	static uint32_t down = 0;
	static const int32_t at = getenv("T4P_DEBUG_ASK_AT") ? atoi(getenv("T4P_DEBUG_ASK_AT")) : -1;
	static bool raised = false;
	if (TestKeys() && !raised && at >= 0 && GlobalCounter + 30 >= at) {   // in front, as a game is that was just started by a click
		raised = true;
		[NSApp activateIgnoringOtherApps:YES];
		SDL_RaiseWindow(sdl_window);
	}
	if (!TestKeys() || at < 0 || step > 1 || (step == 0 && GlobalCounter < at) || (step == 1 && SDL_GetTicks() - down < 100))
		return;
	fprintf(stderr, "ASK: F4 %s; active %d, key window \"%s\"\n", step ? "up" : "down", NSApp.active, (NSApp.keyWindow.title ?: @"none").UTF8String);
	fflush(stderr);
	NSString* letter = [NSString stringWithFormat:@"%C", (unichar)NSF4FunctionKey];
	[NSApp postEvent:[NSEvent keyEventWithType:step ? NSEventTypeKeyUp : NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagFunction timestamp:NSProcessInfo.processInfo.systemUptime
	                              windowNumber:NSApp.keyWindow.windowNumber context:nil characters:letter charactersIgnoringModifiers:letter isARepeat:NO keyCode:118]
	         atStart:NO];
	down = SDL_GetTicks();
	step++;
}

// T4P_DEBUG_ASK="question|question|...": with T4P_DEBUG_ASK_AT, typed into the field and sent with the button, one after
// the other; "[12]" clicks that link of the last answer, "STOP" presses Stop a second later, "FETCH" follows the link to the
// walkthrough, "BACK" goes back to the game at once - T4P_DEBUG_ASK_AT's second number opens the window again. After the last answer the window closes in T4P_DEBUG_ASK_CLOSE seconds (2).
static void TestRound() {
	static const char* script = getenv("T4P_DEBUG_ASK_AT") ? (getenv("T4P_DEBUG_ASK") ? getenv("T4P_DEBUG_ASK") : "") : nullptr;
	static NSMutableArray* steps = nil;
	static uint32_t due = 0;
	static int32_t pictures = 0;
	static bool was_waiting = false;
	if (!script || !controller.isOpen)
		return;
	const uint32_t now = SDL_GetTicks();
	if (!steps) {
		steps = [[[NSString stringWithUTF8String:script] componentsSeparatedByString:@"|"] mutableCopy];
		[steps removeObject:@""];
		due = now + 1500;
	}
	const bool waiting = controller.waitingFor != 0 || controller.fetching;
	if (was_waiting && !waiting) {
		T4PAskTurn* turn = controller.turns.lastObject;
		fprintf(stderr, "ASK: after %u ms: %s%s | %s | %lu paragraphs | field \"%s\"\n", now, turn.problem ? "PROBLEM " : "", (turn.answer ?: turn.problem ?: @"-").UTF8String,
		        (turn.foot ?: @"").UTF8String, (unsigned long)turn.paragraphs.count, controller.field.stringValue.UTF8String);
		fflush(stderr);
		due = now + 700;
	}
	was_waiting = waiting;
	NSString* step = steps.firstObject;
	if (now < due || (waiting && ![step isEqual:@"STOP"] && ![step isEqual:@"BACK"]))
		return;
	TestPicture(++pictures);
	if (!step) {
		static uint32_t close_at = 0;
		const char* wait = getenv("T4P_DEBUG_ASK_CLOSE");
		if (!close_at)
			close_at = now + (wait ? (uint32_t)(atof(wait) * 1000) : 2000);
		due = now + 200;
		if (now >= close_at) {
			fprintf(stderr, "ASK: window %.0fx%.0f key %d on screen %d visible %d, game full screen %d, number %ld; note \"%s\" problem \"%s\"; closing\n", controller.window.frame.size.width,
			        controller.window.frame.size.height, controller.window.keyWindow, controller.window.onActiveSpace, (controller.window.occlusionState & NSWindowOcclusionStateVisible) != 0,
			        ([controller game].styleMask & NSWindowStyleMaskFullScreen) != 0, (long)controller.window.windowNumber,
			        (controller.note ?: @"").UTF8String, (controller.problem ?: @"").UTF8String);
			fflush(stderr);
			due = now + 5000;
			if (TestKeys())
				TestPress(@"\x1b", 53);
			else
				[controller leave:nil];
		}
		return;
	}
	[steps removeObjectAtIndex:0];
	due = now + 1000;
	if ([step isEqual:@"STOP"]) {
		[controller.askButton performClick:nil];
	} else if ([step isEqual:@"BACK"]) {
		[controller leave:nil];
	} else if ([step isEqual:@"FETCH"]) {
		[controller textView:controller.talk clickedOnLink:[NSURL URLWithString:kFetchLink] atIndex:0];
	} else if ([step hasPrefix:@"["]) {
		NSRange at = [controller.talk.string rangeOfString:step options:NSBackwardsSearch];
		id link = at.location == NSNotFound ? nil : [controller.talk.textStorage attribute:NSLinkAttributeName atIndex:at.location + 1 effectiveRange:nil];
		if (link)
			[controller textView:controller.talk clickedOnLink:link atIndex:at.location + 1];
		NSStackView* shown = (NSStackView*)controller.popover.contentViewController.view;
		fprintf(stderr, "ASK: link %s %s: \"%s\"\n", step.UTF8String, link ? "clicked" : "NOT FOUND", controller.popover.shown ? ((NSTextField*)shown.views.lastObject).stringValue.UTF8String : "-");
		fflush(stderr);
	} else if (TestKeys()) {
		for (NSUInteger i = 0; i < step.length; i++)
			TestPress([step substringWithRange:NSMakeRange(i, 1)], 0);
		TestPress(@"\r", 36);
	} else {
		controller.field.stringValue = step;
		[controller showControls];
		[controller.askButton performClick:nil];
	}
}

void T4PAskPanelEvents() {
	if (t4p_ask_socket < 0 && !controller)
		return;
	@autoreleasepool {
		TestOpen();
		if (t4p_ask_state.load() == T4P_ASK_WANTED) {
			if (!controller)
				controller = [[T4PAskController alloc] init];
			t4p_ask_state.store(T4P_ASK_OPEN);
			[controller open];
		}
		// An answer may come while the player has gone back to the game: it is there when the window opens again.
		static uint32_t looked = 0;
		if (!controller || (!controller.isOpen && SDL_GetTicks() - looked < 250))
			return;
		looked = SDL_GetTicks();
		const bool was_up = t4p_ask_socket >= 0;
		for (NSDictionary* message in LinkHear())
			[controller hear:message];
		if (was_up && t4p_ask_socket < 0) {
			[controller linkIsDown];
			[controller show];
		}
		TestRound();
	}
}

void T4PAskPanelNoteGameKey(int32_t scancode, uint32_t window) {
	if (controller.isOpen && !controller.window.keyWindow && window == SDL_GetWindowID(sdl_window) &&
	    (scancode == SDL_SCANCODE_ESCAPE || scancode == SDL_SCANCODE_F4))
		[controller leave:nil];
}
