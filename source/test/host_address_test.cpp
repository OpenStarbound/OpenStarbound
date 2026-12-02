#include "StarHostAddress.hpp"
#include "StarTcp.hpp"

#include "gtest/gtest.h"

using namespace Star;

TEST(HostAddress, All) {
  EXPECT_TRUE(HostAddress::localhost(NetworkMode::IPv4).isLocalHost());
  EXPECT_TRUE(HostAddress::localhost(NetworkMode::IPv6).isLocalHost());
  EXPECT_TRUE(HostAddress("*").isZero());
  EXPECT_TRUE(HostAddress("::").isZero());
  EXPECT_TRUE(HostAddress("127.0.0.1").isLocalHost());
  EXPECT_TRUE(HostAddress("::1").isLocalHost());
  EXPECT_EQ(HostAddress("*").mode(), NetworkMode::IPv4);
  EXPECT_EQ(HostAddress("::").mode(), NetworkMode::IPv6);
}

TEST(HostAddressWithPort, All) {
  EXPECT_EQ(HostAddressWithPort("*:80").port(), 80);
  EXPECT_EQ(HostAddressWithPort(":::80").port(), 80);
  EXPECT_EQ(HostAddressWithPort("[::]:80").port(), 80);
  EXPECT_TRUE(HostAddressWithPort("[::]:80").address().isZero());
  EXPECT_TRUE(HostAddressWithPort("[::1]:80").address().isLocalHost());
}

TEST(HostAddress, NumericOnly) {
  EXPECT_TRUE(HostAddress::parseNumeric("192.0.2.1"));
  EXPECT_TRUE(HostAddress::parseNumeric("2001:db8::1"));
  EXPECT_FALSE(HostAddress::parseNumeric("localhost"));
  EXPECT_FALSE(HostAddress::parseNumeric("*"));
  EXPECT_FALSE(HostAddress::parseNumeric(""));
  EXPECT_FALSE(HostAddress::parseNumeric(String("192.0.2.1\0bad", 13)));
  EXPECT_TRUE(HostAddress::parseNumeric("192.0.2.1")->sameHost(*HostAddress::parseNumeric("::ffff:192.0.2.1")));
  EXPECT_FALSE(HostAddress::parseNumeric("192.0.2.2")->sameHost(*HostAddress::parseNumeric("::ffff:192.0.2.1")));
}

namespace {
// Returns the server end of a fresh loopback connection on an OS-assigned port.
pair<TcpSocketPtr, TcpSocketPtr> proxyTestConnection(TcpSocketPtr const& listener) {
  auto client = TcpSocket::connectTo(HostAddressWithPort(HostAddress::localhost(), listener->localAddress().port()));
  return {client, listener->accept()};
}
}

TEST(ProxyProtocol, ReadsHeadersWithoutConsumingPayload) {
  auto listener = TcpSocket::listen(HostAddressWithPort(HostAddress::localhost(), 0));
  ASSERT_NE(listener->localAddress().port(), 0);
  auto check = [&](std::string const& header, Maybe<HostAddress> const& expected) {
    auto [client, accepted] = proxyTestConnection(listener);
    ASSERT_TRUE(accepted);
    auto data = header + "X";
    ASSERT_EQ(client->send(data.data(), data.size()), data.size());
    auto address = TcpSocket::receiveProxyAddress(accepted, 1000);
    EXPECT_EQ(address.isValid(), expected.isValid());
    if (address && expected)
      EXPECT_EQ(*address, *expected);
    char payload = 0;
    EXPECT_EQ(accepted->receive(&payload, 1), 1u);
    EXPECT_EQ(payload, 'X');
  };
  check("PROXY TCP4 192.0.2.1 198.51.100.2 1234 21025\r\n", HostAddress::parseNumeric("192.0.2.1"));
  check("PROXY TCP6 2001:db8::1 2001:db8::2 1 65535\r\n", HostAddress::parseNumeric("2001:db8::1"));
  unsigned char v2[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n',
      0x21, 0x11, 0, 15, 192, 0, 2, 1, 198, 51, 100, 2, 0, 1, 0x52, 0x21, 0xea, 0, 0};
  check(std::string((char const*)v2, sizeof(v2)), HostAddress::parseNumeric("192.0.2.1"));
  unsigned char v2ipv6[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n',
      0x21, 0x21, 0, 36, 0x20, 1, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1,
      0x20, 1, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0x52, 0x21};
  check(std::string((char const*)v2ipv6, sizeof(v2ipv6)), HostAddress::parseNumeric("2001:db8::1"));
  // No header, v2 LOCAL and v2 UNSPEC keep the socket address.
  check("", {});
  unsigned char v2local[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n', 0x20, 0x00, 0, 0};
  check(std::string((char const*)v2local, sizeof(v2local)), {});
  unsigned char v2unspec[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n', 0x21, 0x00, 0, 2, 1, 2};
  check(std::string((char const*)v2unspec, sizeof(v2unspec)), {});

  auto [client, accepted] = proxyTestConnection(listener);
  ASSERT_TRUE(accepted);
  client->close();
  EXPECT_FALSE(TcpSocket::receiveProxyAddress(accepted, 1000));
}

TEST(ProxyProtocol, RejectsInvalidAndIncompleteHeaders) {
  auto listener = TcpSocket::listen(HostAddressWithPort(HostAddress::localhost(), 0));
  ASSERT_NE(listener->localAddress().port(), 0);
  auto check = [&](std::string const& header) {
    auto [client, accepted] = proxyTestConnection(listener);
    ASSERT_TRUE(accepted);
    ASSERT_EQ(client->send(header.data(), header.size()), header.size());
    EXPECT_THROW(TcpSocket::receiveProxyAddress(accepted, 100), NetworkException);
  };
  check("PROXY UNKNOWN\r\n");
  check("PROXY TCP4 localhost 198.51.100.2 1 2\r\n");
  check("PROXY TCP4 192.0.2.1 198.51.100.2 65536 2\r\n");
  check(std::string("PROXY TCP4 192.0.2.1\0bad 198.51.100.2 1 2\r\n", 43));
  unsigned char v2udp[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n',
      0x21, 0x12, 0, 12, 192, 0, 2, 1, 198, 51, 100, 2, 0, 1, 0x52, 0x21};
  check(std::string((char const*)v2udp, sizeof(v2udp)));
  unsigned char v2oversize[] = {'\r', '\n', '\r', '\n', 0, '\r', '\n', 'Q', 'U', 'I', 'T', '\n', 0x21, 0x11, 0x10, 0x01};
  check(std::string((char const*)v2oversize, sizeof(v2oversize)));
  check(std::string(107, 'P'));
  check("PROXY TCP4");
}
