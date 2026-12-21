/*
*	Part of the Oxygen Engine / Sonic 3 A.I.R. software distribution.
*	Copyright (C) 2017-2026 by Eukaryot
*
*	Published under the GNU GPLv3 open source software license, see license.txt
*	or https://www.gnu.org/licenses/gpl-3.0.en.html
*/

#include "oxygen/pch.h"
#include "oxygen/network/EngineServerClient.h"

#include "oxygen_netcore/serverclient/NetplaySetupPackets.h"
#include "oxygen_netcore/serverclient/ProtocolVersion.h"

#if defined(RMX_PLATFORM_PS3)
#include <netex/libnetctl.h>
#endif

EngineServerClient::SocketUsage EngineServerClient::getSocketUsage()
{
#if defined(PLATFORM_WEB)

	// Emscripten does not support UDP, so we need to use WebSockets
	return SocketUsage::WEBSOCKETS;

#else

	// UDP is the default, but TCP can be selected for testing; this should work for all platforms that support UDP as well
	//return SocketUsage::TCP;
	return SocketUsage::UDP;

#endif
}

bool EngineServerClient::resolveGameServerHostName(const std::string& hostName, std::string& outServerIP, bool useIPv6)
{
	return Sockets::resolveToIP(hostName, outServerIP, useIPv6);
}


EngineServerClient::EngineServerClient() :
	mConnectionManager((getSocketUsage() == SocketUsage::UDP) ? &mUDPSocket : nullptr, nullptr, *this, network::HIGHLEVEL_PROTOCOL_VERSION_RANGE)
{
#if defined(DEBUG) && 0
	// Just for testing / debugging
	mConnectionManager.mDebugSettings.mSendingPacketLoss = 0.2f;
	mConnectionManager.mDebugSettings.mReceivingPacketLoss = 0.2f;
	mConnectionManager.mDebugSettings.mReceivingDelayAverage = 0.2f;
	mConnectionManager.mDebugSettings.mReceivingDelayVariance = 0.2f;
#endif
}

EngineServerClient::~EngineServerClient()
{
}

bool EngineServerClient::setupClient(bool useIPv6)
{
#if defined(RMX_PLATFORM_PS3)
	useIPv6 = false;
#endif

	mUseIPv6 = useIPv6;
	Sockets::startupSockets();

	if (getSocketUsage() == SocketUsage::UDP)
	{
		// Setup socket & connection manager
		if (!mUDPSocket.bindToAnyPort(mUseIPv6 ? Sockets::ProtocolFamily::IPv6 : Sockets::ProtocolFamily::IPv4))
		{
			RMX_ERROR("Socket bind to any port failed", return false);
		}
	}

	mConnectionState = ConnectionState::NOT_CONNECTED;
	return true;
}

void EngineServerClient::shutdownClient()
{
	if (nullptr != mListener)
		mListener->onShutdown();

	mNetplayManager.closeConnections();
	mConnectionManager.terminateAllConnections();
}

void EngineServerClient::updateClient(float timeElapsed)
{
#if defined(RMX_PLATFORM_PS3)
	const uint64 updateStartTimestamp = ConnectionManager::getCurrentTimestamp();
	{
		int netState = 0;
		if (cellNetCtlGetState(&netState) == CELL_OK)
		{
			const bool netUp = (netState == CELL_NET_CTL_STATE_IPObtained);
			if (!netUp && mNetworkUp && mConnectionState != ConnectionState::NOT_CONNECTED)
			{
				if (mServerConnection.getState() != NetConnection::State::EMPTY)
					mServerConnection.disconnect(NetConnection::DisconnectReason::UNKNOWN);
				mConnectionState = ConnectionState::FAILED;
			}
			else if (netUp && !mNetworkUp && mConnectionState != ConnectionState::NOT_CONNECTED)
			{
				mServerConnection.disconnect(NetConnection::DisconnectReason::UNKNOWN);
				mUDPSocket.bindToAnyPort(Sockets::ProtocolFamily::IPv4);

				const uint64 now = ConnectionManager::getCurrentTimestamp();
				mLastConnectionAttemptTimestamp = (now > 28000) ? (now - 28000) : 0;
			}
			mNetworkUp = netUp;
		}
	}
#endif

	// First update the server connection
	if (mServerConnection.getState() != NetConnection::State::EMPTY)
	{
		if (mServerConnection.getState() == NetConnection::State::DISCONNECTED)
		{
			// Try connecting once again after 30 seconds
			mConnectionState = ConnectionState::FAILED;
#if defined(RMX_PLATFORM_PS3)
			if (mNetworkUp && ConnectionManager::getCurrentTimestamp() > mLastConnectionAttemptTimestamp + 30000)
#else
			if (ConnectionManager::getCurrentTimestamp() > mLastConnectionAttemptTimestamp + 30000)
#endif
			{
				startConnectingToServer();
			}
		}
		else
		{
			// Check for new packets
			mConnectionManager.updateConnectionManager();
		}

		switch (mConnectionState)
		{
			case ConnectionState::CONNECTING:
			{
				// Wait until connected
				if (mServerConnection.getState() == NetConnection::State::CONNECTED)
				{
					mServerConnection.sendRequest(mGetServerFeaturesRequest);
					mConnectionState = ConnectionState::WAIT_FOR_FEATURES;
				}
				break;
			}

			case ConnectionState::WAIT_FOR_FEATURES:
			{
				switch (mGetServerFeaturesRequest.getState())
				{
					case highlevel::RequestBase::State::SUCCESS:
					{
						// Ready for actual online feature use
						mConnectionState = ConnectionState::READY;
#if defined(RMX_PLATFORM_PS3)
						mCachedServerIPFailures = 0;
						mLastKeepAliveTimestamp = ConnectionManager::getCurrentTimestamp();
#endif
						break;
					}

					case highlevel::RequestBase::State::FAILED:
					{
						// That failed...
						mServerConnection.clear();
						mConnectionState = ConnectionState::FAILED;
						break;
					}

					default:
						break;
				}
				break;
			}
#if defined(RMX_PLATFORM_PS3)

			case ConnectionState::READY:
			{
				const uint64 now = ConnectionManager::getCurrentTimestamp();
				if (now >= mLastKeepAliveTimestamp + 15000)
				{
					mLastKeepAliveTimestamp = now;
					mServerConnection.sendRequest(mKeepAliveRequest);
				}
				break;
			}
#endif

			default:
				break;
		}
	}

	// Now update netplay
	mNetplayManager.updateConnections(timeElapsed);
#if defined(RMX_PLATFORM_PS3)

	const uint64 updateDuration = ConnectionManager::getCurrentTimestamp() - updateStartTimestamp;
	if (updateDuration > 50)
		RMX_LOG_INFO("EngineServerClient::updateClient took " << updateDuration << " ms");
#endif
}

void EngineServerClient::connectToServer()
{
	if (mConnectionState == ConnectionState::NOT_CONNECTED || mConnectionState == ConnectionState::FAILED)
	{
		// Start connecting now
		startConnectingToServer();
	}
}

void EngineServerClient::disconnectFromServer()
{
	mServerConnection.disconnect(NetConnection::DisconnectReason::MANUAL_LOCAL);
}

const network::GetServerFeaturesRequest::Response& EngineServerClient::getServerFeatures() const
{
	return mGetServerFeaturesRequest.mResponse;
}

bool EngineServerClient::onReceivedPacket(ReceivedPacketEvaluation& evaluation)
{
	switch (evaluation.mPacketType)
	{
		case network::ConnectToNetplayPacket::PACKET_TYPE:
		{
			// Pass on to netplay
			return NetplayManager::instance().onReceivedGameServerPacket(evaluation);
		}
	}

	// Pass to listener
	if (nullptr == mListener)
		return false;
	return mListener->onReceivedPacket(evaluation);
}

void EngineServerClient::startConnectingToServer()
{
	SocketAddress serverAddress;
	{
		const Configuration::GameServerBase& config = Configuration::instance().mGameServerBase;
		std::string serverIP;
#if defined(RMX_PLATFORM_PS3)
		if (!mCachedServerIP.empty() && mCachedServerIPFailures < 3)
		{
			serverIP = mCachedServerIP;
			++mCachedServerIPFailures;
		}
		else
		{
			if (!resolveGameServerHostName(config.mServerHostName, serverIP, mUseIPv6))
			{
				mConnectionState = ConnectionState::FAILED;
				return;
			}
			mCachedServerIP = serverIP;
			mCachedServerIPFailures = 0;
		}
#else
		if (!resolveGameServerHostName(config.mServerHostName, serverIP, mUseIPv6))
		{
			mConnectionState = ConnectionState::FAILED;
			return;
		}
#endif

		switch (getSocketUsage())
		{
			case SocketUsage::UDP:			serverAddress.set(serverIP, (uint16)config.mServerPortUDP);  break;
			case SocketUsage::TCP:			serverAddress.set(serverIP, (uint16)config.mServerPortTCP);  break;
			case SocketUsage::WEBSOCKETS:	serverAddress.set(serverIP, (uint16)config.mServerPortWSS);  break;
		}
	}

	mServerConnection.startConnectTo(mConnectionManager, serverAddress);
	mLastConnectionAttemptTimestamp = ConnectionManager::getCurrentTimestamp();
	mConnectionState = ConnectionState::CONNECTING;
}
