using './main.bicep'

param name = 'bbcube'
param cloudCode = readEnvironmentVariable('CUBE_CLOUD_CODE', 'xxx') // scripts/deploy.sh picks and keeps it
param iotHubSku = 'F1'
param gitHubAppId = ''
param pairingClientId = '00000000-0000-0000-0000-000000000000' // app registration for the pairing page
