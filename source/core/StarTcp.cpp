#include "StarTcp.hpp"
#include "StarLogging.hpp"
#include "StarNetImpl.hpp"
#include "StarTime.hpp"

#include <algorithm>
#include <sstream>
#include <vector>

namespace Star {

size_t TcpSocket::proxyReceive(TcpSocketPtr const& socket, char* data, size_t length, bool peek, int64_t deadline) {
  int flags = peek ? MSG_PEEK : 0;
#ifdef STAR_SYSTEM_LINUX
  flags |= MSG_NOSIGNAL;
#endif
  while (true) {
    auto count = ::recv(socket->m_impl->socketDesc, data, length, flags);
    if (count >= 0)
      return (size_t)count;
    if (!netErrorInterrupt())
      throw NetworkException(strf("Error reading PROXY header: {}", netErrorString()));
    if (Time::monotonicMilliseconds() >= deadline)
      throw NetworkException("Timed out reading PROXY header");
    Thread::sleep(5);
  }
}

void TcpSocket::proxyReadExact(TcpSocketPtr const& socket, char* data, size_t length, int64_t deadline) {
  while (length) {
    auto count = proxyReceive(socket, data, length, false, deadline);
    if (!count)
      throw NetworkException("Connection closed while reading PROXY header");
    data += count;
    length -= count;
  }
}

Maybe<HostAddress> TcpSocket::readProxyRequest(TcpSocketPtr const& socket, unsigned timeout) {
  auto deadline = Time::monotonicMilliseconds() + timeout;
  socket->setNonBlocking(true);

  // Check for PROXY V1 or V2 header.
  char first;
  if (!proxyReceive(socket, &first, 1, true, deadline) || (first != 'P' && first != '\r'))
    return {};

  proxyReadExact(socket, &first, 1, deadline);
  if (first == 'P')
    return handleProxyV1Request(socket, first, deadline);
  if (first == '\r')
    return handleProxyV2Request(socket, first, deadline);
  throw NetworkException("Invalid PROXY header signature"); // Should never happen
}

Maybe<HostAddress> TcpSocket::handleProxyV1Request(TcpSocketPtr const& socket, char first, int64_t deadline) {
  std::string line(1, first);
  while (line.size() < 107 && line.back() != '\n') {
    char c;
    proxyReadExact(socket, &c, 1, deadline);
    line += c;
  }
  if (line.size() < 2 || line.substr(line.size() - 2) != "\r\n")
    throw NetworkException("Invalid or oversized PROXY v1 header");
  line.resize(line.size() - 2);
  std::istringstream stream(line);
  std::string prefix, protocol, source, destination, sourcePort, destinationPort, extra;
  if (!(stream >> prefix >> protocol >> source >> destination >> sourcePort >> destinationPort) || (stream >> extra)
      || line != prefix + " " + protocol + " " + source + " " + destination + " " + sourcePort + " " + destinationPort)
    throw NetworkException("Invalid PROXY v1 header");
  auto validPort = [](std::string const& port) {
    if (port.empty() || port.size() > 5)
      return false;
    unsigned value = 0;
    for (char c : port) {
      if (c < '0' || c > '9')
        return false;
      value = value * 10 + c - '0';
    }
    return value <= 65535;
  };
  auto src = HostAddress::parseNumeric(String(source));
  auto dst = HostAddress::parseNumeric(String(destination));
  if (prefix != "PROXY" || (protocol != "TCP4" && protocol != "TCP6") || !src || !dst
      || src->mode() != dst->mode() || src->mode() != (protocol == "TCP4" ? NetworkMode::IPv4 : NetworkMode::IPv6)
      || !validPort(sourcePort) || !validPort(destinationPort))
    throw NetworkException("Invalid PROXY v1 address or port");
  return *src;
}

Maybe<HostAddress> TcpSocket::handleProxyV2Request(TcpSocketPtr const& socket, char first, int64_t deadline) {
  static unsigned char const signature[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n'};
  unsigned char header[16];
  header[0] = (unsigned char)first;
  proxyReadExact(socket, (char*)header + 1, sizeof(header) - 1, deadline);
  if (!std::equal(signature, signature + sizeof(signature), header) || (header[12] != 0x20 && header[12] != 0x21))
    throw NetworkException("Invalid PROXY v2 signature or command");
  // LOCAL commands (such as proxy health checks) and UNSPEC addresses use the socket address.
  bool local = header[12] == 0x20 || header[13] == 0x00;
  size_t addressLength = local ? 0 : header[13] == 0x11 ? 12
    : header[13] == 0x21                                ? 36
                                                        : 0;
  size_t length = ((size_t)header[14] << 8) | header[15];
  if ((!local && !addressLength) || length < addressLength || length > 4096)
    throw NetworkException("Invalid or oversized PROXY v2 address block");
  std::vector<unsigned char> data(length);
  proxyReadExact(socket, (char*)data.data(), data.size(), deadline);
  if (local)
    return {};
  return HostAddress(header[13] == 0x11 ? NetworkMode::IPv4 : NetworkMode::IPv6, data.data());
}

TcpSocketPtr TcpSocket::connectTo(HostAddressWithPort const& addressWithPort) {
  auto socket = TcpSocketPtr(new TcpSocket(addressWithPort.address().mode()));
  socket->connect(addressWithPort);
  return socket;
}

TcpSocketPtr TcpSocket::listen(HostAddressWithPort const& addressWithPort) {
  auto socket = TcpSocketPtr(new TcpSocket(addressWithPort.address().mode()));
  socket->bind(addressWithPort);
  ((Socket&)(*socket)).listen(32);
  return socket;
}

TcpSocketPtr TcpSocket::accept() {
  ReadLocker locker(m_mutex);

  if (m_socketMode != SocketMode::Bound)
    throw SocketClosedException("TcpSocket not bound in TcpSocket::accept");

  struct sockaddr_storage sockAddr;
  socklen_t sockAddrLen = sizeof(sockAddr);

  auto socketDesc = ::accept(m_impl->socketDesc, (struct sockaddr*)&sockAddr, &sockAddrLen);

  if (invalidSocketDescriptor(socketDesc)) {
    if (netErrorInterrupt())
      return {};
    throw NetworkException(strf("Cannot accept connection: {}", netErrorString()));
  }

  auto socketImpl = make_shared<SocketImpl>();
  socketImpl->socketDesc = socketDesc;

#if defined STAR_SYSTEM_MACOS || defined STAR_SYSTEM_FREEBSD
  // Don't generate sigpipe
  int set = 1;
  socketImpl->setSockOpt(SOL_SOCKET, SO_NOSIGPIPE, (void*)&set, sizeof(int));
#endif

  TcpSocketPtr sockPtr(new TcpSocket(m_localAddress.address().mode(), socketImpl));

  sockPtr->m_localAddress = m_localAddress;
  setAddressFromNative(sockPtr->m_remoteAddress, m_localAddress.address().mode(), &sockAddr);
  Logger::debug("accept from {} ({})", sockPtr->m_remoteAddress, sockPtr->m_impl->socketDesc);

  return sockPtr;
}

void TcpSocket::setNoDelay(bool noDelay) {
  ReadLocker locker(m_mutex);
  checkOpen("TcpSocket::setNoDelay");

  int flag = noDelay ? 1 : 0;
  m_impl->setSockOpt(IPPROTO_TCP, TCP_NODELAY, (char*)&flag, sizeof(flag));
}

size_t TcpSocket::receive(char* data, size_t size) {
  ReadLocker locker(m_mutex);
  checkOpen("TcpSocket::receive");

  if (m_socketMode == SocketMode::Closed)
    throw SocketClosedException("TcpSocket not open in TcpSocket::receive");

  int flags = 0;
#ifdef STAR_SYSTEM_LINUX
  // Don't generate sigpipe
  flags |= MSG_NOSIGNAL;
#endif

  auto r = ::recv(m_impl->socketDesc, data, size, flags);
  if (r < 0) {
    if (m_socketMode == SocketMode::Shutdown) {
      throw SocketClosedException("Connection closed");
    } else if (netErrorConnectionReset()) {
      doShutdown();
      throw SocketClosedException("Connection reset");
    } else if (netErrorInterrupt()) {
      r = 0;
    } else {
      throw NetworkException(strf("tcp recv error: {}", netErrorString()));
    }
  }

  return r;
}

size_t TcpSocket::send(char const* data, size_t size) {
  ReadLocker locker(m_mutex);
  checkOpen("TcpSocket::send");

  if (m_socketMode == SocketMode::Closed)
    throw SocketClosedException("TcpSocket not open in TcpSocket::send");

  int flags = 0;
#ifdef STAR_SYSTEM_LINUX
  // Don't generate sigpipe
  flags |= MSG_NOSIGNAL;
#endif

  auto w = ::send(m_impl->socketDesc, data, size, flags);
  if (w < 0) {
    if (m_socketMode == SocketMode::Shutdown) {
      throw SocketClosedException("Connection closed");
    } else if (netErrorConnectionReset()) {
      doShutdown();
      throw SocketClosedException("Connection reset");
    } else if (netErrorInterrupt()) {
      w = 0;
    } else {
      throw NetworkException(strf("tcp send error: {}", netErrorString()));
    }
  }

  return w;
}

HostAddressWithPort TcpSocket::localAddress() const {
  ReadLocker locker(m_mutex);
  return m_localAddress;
}

HostAddressWithPort TcpSocket::remoteAddress() const {
  ReadLocker locker(m_mutex);
  return m_remoteAddress;
}

TcpSocket::TcpSocket(NetworkMode networkMode) : Socket(SocketType::Tcp, networkMode) {}

TcpSocket::TcpSocket(NetworkMode networkMode, SocketImplPtr impl) : Socket(networkMode, impl, SocketMode::Connected) {}

void TcpSocket::connect(HostAddressWithPort const& addressWithPort) {
  WriteLocker locker(m_mutex);
  checkOpen("TcpSocket::connect");

  if (m_networkMode != addressWithPort.address().mode())
    throw NetworkException("Socket address type mismatch between address and socket.");

  struct sockaddr_storage sockAddr;
  socklen_t sockAddrLen;
  setNativeFromAddress(addressWithPort, &sockAddr, &sockAddrLen);
  if (::connect(m_impl->socketDesc, (struct sockaddr*)&sockAddr, sockAddrLen) < 0)
    throw NetworkException(strf("cannot connect to {}: {}", addressWithPort, netErrorString()));

#if defined STAR_SYSTEM_MACOS || defined STAR_SYSTEM_FREEBSD
  // Don't generate sigpipe
  int set = 1;
  m_impl->setSockOpt(SOL_SOCKET, SO_NOSIGPIPE, (void*)&set, sizeof(set));
#endif

  m_socketMode = SocketMode::Connected;
  m_remoteAddress = addressWithPort;
}

TcpServer::TcpServer(HostAddressWithPort const& address) : m_hostAddress(address) {
  m_hostAddress = address;
  m_listenSocket = TcpSocket::listen(address);
  m_listenSocket->setNonBlocking(true);
  Logger::debug("TcpServer listening on: {}", address);
}

TcpServer::TcpServer(uint16_t port) : TcpServer(HostAddressWithPort("*", port)) {}

TcpServer::~TcpServer() {
  stop();
}

void TcpServer::stop() {
  m_listenSocket->shutdown();
  m_callbackThread.finish();
  m_listenSocket->close();
}

bool TcpServer::isListening() const {
  return m_listenSocket->isActive();
}

TcpSocketPtr TcpServer::accept(unsigned timeout) {
  MutexLocker locker(m_mutex);
  Socket::poll({{m_listenSocket, {true, false}}}, timeout);
  try {
    return m_listenSocket->accept();
  } catch (SocketClosedException const&) {
    return {};
  }
}

void TcpServer::setAcceptCallback(AcceptCallback callback, unsigned timeout) {
  MutexLocker locker(m_mutex);
  m_callback = callback;
  if (m_listenSocket->isActive() && !m_callbackThread) {
    m_callbackThread = Thread::invoke("TcpServer::acceptCallback", [this, timeout]() {
        try {
          while (true) {
            TcpSocketPtr conn;
            try {
              conn = accept(timeout);
            } catch (NetworkException const& e) {
              Logger::error("TcpServer caught exception accepting connection {}", outputException(e, false));
            }

            if (conn)
              m_callback(conn);

            if (!m_listenSocket->isActive())
              break;
          }
        } catch (std::exception const& e) {
          Logger::error("TcpServer will close, listener thread caught exception:  {}", outputException(e, true));
          m_listenSocket->close();
        }
      });
  }
}

}
