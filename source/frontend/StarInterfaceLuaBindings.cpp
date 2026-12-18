#include "StarInterfaceLuaBindings.hpp"
#include "StarCharSelection.hpp"
#include "StarChat.hpp"
#include "StarClientCommandProcessor.hpp"
#include "StarGuiContext.hpp"
#include "StarJsonExtra.hpp"
#include "StarLuaGameConverters.hpp"
#include "StarMainInterface.hpp"
#include "StarPlayer.hpp"
#include "StarUniverseClient.hpp"
#include "StarWidgetLuaBindings.hpp"

namespace Star {

LuaCallbacks LuaBindings::makeInterfaceCallbacks(MainInterface* mainInterface) {
  LuaCallbacks callbacks;

  callbacks.registerCallbackWithSignature<bool>(
    "hudVisible", bind(mem_fn(&MainInterface::hudVisible), mainInterface));
  callbacks.registerCallbackWithSignature<void, bool>(
    "setHudVisible", bind(mem_fn(&MainInterface::setHudVisible), mainInterface, _1));

  callbacks.registerCallback("bindCanvas", [mainInterface](String const& canvasName, Maybe<bool> ignoreInterfaceScale) -> Maybe<CanvasWidgetPtr> {
    if (auto canvas = mainInterface->fetchCanvas(canvasName, ignoreInterfaceScale.value(false)))
      return canvas;
    return {};
  });

  
  callbacks.registerCallback("bindRegisteredPane", [mainInterface](String const& registeredPaneName) -> Maybe<LuaCallbacks> {
    if (auto pane = mainInterface->paneManager()->maybeRegisteredPane(MainInterfacePanesNames.getLeft(registeredPaneName)))
      return pane->makePaneCallbacks();
    return {};
  });
  
  callbacks.registerCallback("displayRegisteredPane", [mainInterface](String const& registeredPaneName) {
    auto pane = MainInterfacePanesNames.getLeft(registeredPaneName);
    auto paneManager = mainInterface->paneManager();
    if (paneManager->maybeRegisteredPane(pane))
      paneManager->displayRegisteredPane(pane);
  });

  callbacks.registerCallback("scale", []() {
    return GuiContext::singleton().interfaceScale();
  });

  callbacks.registerCallback("queueMessage", [mainInterface](String const& message, Maybe<float> cooldown, Maybe<float> springState) {
    mainInterface->queueMessage(message, cooldown, springState.value(0));
  });

  callbacks.registerCallback("selectPlayer", [mainInterface]() -> RpcPromise<String> {
    // Returns a player UUID, for use with UniverseClient callbacks
    // could be improved:
    // - optionally allow selection of dead players?
    // - maybe make a callback-based variant of this that calls a Lua function on selected players instead, to allow selecting multiple?

    auto promisePair = RpcPromise<String>::createPair();
    auto promise = promisePair.first;
    auto keeper = make_shared<RpcPromiseKeeper<String>>(promisePair.second);

    auto charSelectionMenu = make_shared<CharSelectionPane>(mainInterface->client()->playerStorage(), [=]() {}, [=](PlayerPtr) {}, [=](Uuid) {});

    // callback has to be defined late in order to dismiss the pane in it
    // dismissPane needs a shared pointer, so give a weak pointer (otherwise lambda would keep the menu in memory)
    charSelectionMenu->setSelectCallback([mainInterface, keeper, ptr = asWeak(charSelectionMenu)](PlayerPtr player) {
      keeper->fulfill(player->uuid().hex());
      mainInterface->paneManager()->dismissPane(ptr.lock());
    });

    charSelectionMenu->setReadOnly(true);
    charSelectionMenu->setAnchor(PaneAnchor::Center);
    charSelectionMenu->unlockPosition();
    auto backgrounds = charSelectionMenu->getBG();
    backgrounds.header = std::move(backgrounds.body);
    charSelectionMenu->setBG(backgrounds);
    mainInterface->paneManager()->displayPane(PaneLayer::Window, charSelectionMenu, [keeper, promise](PanePtr const&) {
      if (!promise.finished())
        keeper->fail("Menu dismissed.");
    });
    return promise;
  });

  return callbacks;
}

LuaCallbacks LuaBindings::makeChatCallbacks(MainInterface* mainInterface, UniverseClient* client) {
  LuaCallbacks callbacks;

  auto chat = as<Chat>(mainInterface->paneManager()->registeredPane(MainInterfacePanes::Chat).get());

  callbacks.registerCallback("send", [client](String const& message, Maybe<String> modeName, Maybe<bool> speak, Maybe<JsonObject> data) {
    auto sendMode = modeName ? ChatSendModeNames.getLeft(*modeName) : ChatSendMode::Broadcast;
    client->sendChat(message, sendMode, speak, data);
  });

  // just for SE compat - this shoulda been a utility callback :moyai:
  callbacks.registerCallback("parseArguments", [](String const& args) -> LuaVariadic<Json> {
    return Json::parseSequence(args).toArray();
  });

  callbacks.registerCallback("command", [mainInterface](String const& command) -> StringList {
    return mainInterface->commandProcessor()->handleCommand(command);
  });

  callbacks.registerCallback("addMessage", [client, chat](String const& text, Maybe<Json> config) {
    ChatReceivedMessage message({MessageContext::Mode::CommandResult, ""}, client->clientContext()->connectionId(), "", text);
    if (config) {
      if (auto mode = config->optString("mode"))
        message.context.mode = MessageContextModeNames.getLeft(*mode);
      if (auto channelName = config->optString("channelName"))
        message.context.channelName = std::move(*channelName);
      if (auto portrait = config->optString("portrait"))
        message.portrait = std::move(*portrait);
      if (auto fromNick = config->optString("fromNick"))
        message.fromNick = std::move(*fromNick);
    }
    chat->addMessages({std::move(message)}, config ? config->getBool("showPane", true) : true);
  });

  callbacks.registerCallback("input", [chat]() -> String {
    return chat->currentChat();
  });

  callbacks.registerCallback("setInput", [chat](String const& text, Maybe<bool> moveCursor) -> bool {
    return chat->setCurrentChat(text, moveCursor.value(false));
  });

  callbacks.registerCallback("clear", [chat](Maybe<size_t> count) {
    chat->clear(count.value(std::numeric_limits<size_t>::max()));
  });

  return callbacks;
}

}
