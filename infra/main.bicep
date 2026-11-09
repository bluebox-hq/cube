// Bluebox Cube — cloud side. One resource group, one deployment, no secrets in parameters.
// Deploy: az deployment group create -g <rg> -f infra/main.bicep -p infra/main.bicepparam
targetScope = 'resourceGroup'

@description('Short name used as a prefix for every resource, 3–10 lowercase letters or digits.')
@minLength(3)
@maxLength(10)
param name string = 'bbcube'

@description('Cloud code: three characters the cube is told once. The Functions app becomes <name>-<cloudCode>.azurewebsites.net.')
@minLength(3)
@maxLength(3)
param cloudCode string

@description('Azure region.')
param location string = resourceGroup().location

@description('IoT Hub SKU. F1 is free (one per subscription, 8 000 messages/day); use S1 if F1 is already taken.')
@allowed(['F1', 'S1'])
param iotHubSku string = 'F1'

@description('GitHub App id, written to app settings. The private key goes to Key Vault after deployment.')
param gitHubAppId string = ''

@description('Entra ID tenant that may sign in to the pairing page.')
param pairingTenantId string = tenant().tenantId

@description('App registration (client id) used by App Service authentication for the pairing page.')
param pairingClientId string

// Install-time defaults collected by scripts/deploy.sh. None of these is a secret: the Bluebox
// access token and the Dynatrace platform token go straight to Key Vault, never through Bicep.
@description('Bluebox MCP endpoint.')
param blueboxMcpUrl string = 'https://app.bluebox.ai/v1/mcp'

@description('Default Bluebox workspace id (X-Workspace-Id) for cubes paired without one; empty = the token default.')
param blueboxWorkspaceId string = ''

@description('Default Bluebox workspace name shown on the cube.')
param blueboxWorkspaceName string = ''

@description('Entra ID object id of the account that ran the install. Only it may pair a cube with the install-time defaults, and only its cubes read the install-level secrets. Empty = no defaults for anyone.')
param ownerObjectId string = ''

@description('Default GitHub login of the owner (Assigned to me, merge comments).')
param ownerGitHubLogin string = ''

@description('Default GitHub App installation id; 0 = none, the pairing page asks for it.')
param ownerGitHubInstallationId int = 0

@description('Repository (owner/repo) whose releases are offered to the cubes as firmware updates (ADR 0006). The GitHub App needs Contents: Read on it.')
param firmwareRepository string = 'pawel-siwek/bluebox-cube'

var suffix = toLower(uniqueString(resourceGroup().id))
var storageName = toLower('${name}${suffix}')
var tags = { project: 'bluebox-cube' }

// ---- observability ----------------------------------------------------------------------------

resource logs 'Microsoft.OperationalInsights/workspaces@2023-09-01' = {
  name: '${name}-logs'
  location: location
  tags: tags
  properties: { sku: { name: 'PerGB2018' }, retentionInDays: 30, workspaceCapping: { dailyQuotaGb: 1 } }
}

resource insights 'Microsoft.Insights/components@2020-02-02' = {
  name: '${name}-ai'
  location: location
  tags: tags
  kind: 'web'
  properties: { Application_Type: 'web', WorkspaceResourceId: logs.id, IngestionMode: 'LogAnalytics' }
}

// ---- device side ------------------------------------------------------------------------------

resource hub 'Microsoft.Devices/IotHubs@2023-06-30' = {
  name: '${name}-hub-${suffix}'
  location: location
  tags: tags
  sku: { name: iotHubSku, capacity: 1 }
  properties: {
    minTlsVersion: '1.2'
    disableLocalAuth: false // DPS linking still needs a shared access policy; the Functions use RBAC
    eventHubEndpoints: { events: { retentionTimeInDays: 1, partitionCount: 2 } }
    messagingEndpoints: { fileNotifications: { lockDurationAsIso8601: 'PT1M', ttlAsIso8601: 'PT1H', maxDeliveryCount: 10 } }
    cloudToDevice: { maxDeliveryCount: 10, defaultTtlAsIso8601: 'PT1H', feedback: { lockDurationAsIso8601: 'PT1M', ttlAsIso8601: 'PT1H', maxDeliveryCount: 10 } }
  }
}

resource dps 'Microsoft.Devices/provisioningServices@2022-12-12' = {
  name: '${name}-dps-${suffix}'
  location: location
  tags: tags
  sku: { name: 'S1', capacity: 1 }
  properties: {
    allocationPolicy: 'Hashed'
    iotHubs: [
      {
        location: location
        connectionString: 'HostName=${hub.properties.hostName};SharedAccessKeyName=iothubowner;SharedAccessKey=${hub.listKeys().value[0].primaryKey}'
      }
    ]
  }
}

// ---- state and secrets ------------------------------------------------------------------------

resource storage 'Microsoft.Storage/storageAccounts@2023-05-01' = {
  name: storageName
  location: location
  tags: tags
  sku: { name: 'Standard_LRS' }
  kind: 'StorageV2'
  properties: {
    minimumTlsVersion: 'TLS1_2'
    allowBlobPublicAccess: false
    allowSharedKeyAccess: false
    supportsHttpsTrafficOnly: true
  }
}

resource deployContainer 'Microsoft.Storage/storageAccounts/blobServices/containers@2023-05-01' = {
  name: '${storage.name}/default/functions-deploy'
}

resource vault 'Microsoft.KeyVault/vaults@2023-07-01' = {
  name: '${name}-kv-${suffix}'
  location: location
  tags: tags
  properties: {
    tenantId: tenant().tenantId
    sku: { family: 'A', name: 'standard' }
    enableRbacAuthorization: true
    enableSoftDelete: true
    softDeleteRetentionInDays: 7
    publicNetworkAccess: 'Enabled'
  }
}

// The built-in Event Hub-compatible endpoint of IoT Hub does not accept Microsoft Entra ID, only
// a shared access key, so the DeviceEvents trigger reads it with the hub's `service` policy. The
// connection string lives in Key Vault and reaches the app as a Key Vault reference.
resource eventsConnection 'Microsoft.KeyVault/vaults/secrets@2023-07-01' = {
  parent: vault
  name: 'iothub-events-connection'
  properties: {
    value: 'Endpoint=${hub.properties.eventHubEndpoints.events.endpoint};SharedAccessKeyName=service;SharedAccessKey=${filter(hub.listKeys().value, p => p.keyName == 'service')[0].primaryKey};EntityPath=${hub.properties.eventHubEndpoints.events.path}'
  }
}

// ---- functions --------------------------------------------------------------------------------

resource plan 'Microsoft.Web/serverfarms@2023-12-01' = {
  name: '${name}-plan'
  location: location
  tags: tags
  kind: 'functionapp'
  sku: { tier: 'FlexConsumption', name: 'FC1' }
  properties: { reserved: true }
}

resource functions 'Microsoft.Web/sites@2023-12-01' = {
  name: '${name}-${toLower(cloudCode)}'
  location: location
  tags: tags
  kind: 'functionapp,linux'
  identity: { type: 'SystemAssigned' }
  properties: {
    serverFarmId: plan.id
    httpsOnly: true
    functionAppConfig: {
      deployment: {
        storage: {
          type: 'blobContainer'
          value: '${storage.properties.primaryEndpoints.blob}functions-deploy'
          authentication: { type: 'SystemAssignedIdentity' }
        }
      }
      runtime: { name: 'dotnet-isolated', version: '10.0' }
      scaleAndConcurrency: { maximumInstanceCount: 40, instanceMemoryMB: 2048 }
    }
    siteConfig: {
      minTlsVersion: '1.2'
      appSettings: [
        { name: 'AzureWebJobsStorage__accountName', value: storage.name }
        { name: 'APPLICATIONINSIGHTS_CONNECTION_STRING', value: insights.properties.ConnectionString }
        { name: 'IotHub__HostName', value: hub.properties.hostName }
        // Flat names on purpose: the DeviceEvents trigger refers to these two, and the host on Linux
        // cannot resolve a binding setting whose name contains '__'.
        { name: 'IotHubEventsName', value: hub.properties.eventHubEndpoints.events.path }
        { name: 'IotHubEventsConnection', value: '@Microsoft.KeyVault(VaultName=${vault.name};SecretName=${eventsConnection.name})' }
        { name: 'KeyVault__Uri', value: vault.properties.vaultUri }
        { name: 'GitHub__AppId', value: gitHubAppId }
        { name: 'Pairing__TenantId', value: pairingTenantId }
        { name: 'Sources__BlueboxMcpUrl', value: blueboxMcpUrl }
        { name: 'Owner__ObjectId', value: ownerObjectId }
        { name: 'Owner__GitHubLogin', value: ownerGitHubLogin }
        { name: 'Owner__GitHubInstallationId', value: string(ownerGitHubInstallationId) }
        { name: 'Owner__BlueboxWorkspaceId', value: blueboxWorkspaceId }
        { name: 'Owner__BlueboxWorkspaceName', value: blueboxWorkspaceName }
        { name: 'Firmware__Repository', value: firmwareRepository }
      ]
    }
  }
}

// Pairing endpoints sit behind App Service authentication (Entra ID); the device, webhook and agent-hook routes are excluded.
// Device routes authenticate the cube by its device key in code; the agent hook uses the owner's token (ADR 0007).
resource auth 'Microsoft.Web/sites/config@2023-12-01' = {
  parent: functions
  name: 'authsettingsV2'
  properties: {
    globalValidation: {
      requireAuthentication: true
      unauthenticatedClientAction: 'RedirectToLoginPage'
      excludedPaths: ['/api/webhooks/github', '/api/pair/start/*', '/api/devices/*', '/api/agents/claude-code/events']
    }
    identityProviders: {
      azureActiveDirectory: {
        enabled: true
        // environment().authentication.loginEndpoint is 'https://login.microsoftonline.com/' in public Azure (trailing slash included).
        registration: { openIdIssuer: '${environment().authentication.loginEndpoint}${pairingTenantId}/v2.0', clientId: pairingClientId }
        validation: { allowedAudiences: ['api://${pairingClientId}'] }
      }
    }
    login: { tokenStore: { enabled: true } }
  }
}

// ---- RBAC for the Functions identity ------------------------------------------------------------

var roles = {
  // Officer, not User: the app writes secrets too (a cube's pending key in DeviceHello, the
  // owner's tokens in PairingClaim) and deletes the pending key after approval.
  keyVaultSecretsOfficer: 'b86a8fe4-44ce-4948-aee5-eccb2c155cd7'
  iotHubDataContributor: '4fc6c259-987e-4a07-842e-c321cc9d413f'
  azureEventHubsDataReceiver: 'a638d3c7-ab3a-418d-83e6-5f17a39d4fde'
  storageBlobDataOwner: 'b7e6dc6d-f1e8-4753-8033-0f276bb0955b'
  storageTableDataContributor: '0a9a7e1f-b9d0-4cc4-a60d-0319b160aaa3'
  storageQueueDataContributor: '974c5e8b-45b9-4653-ba55-5f855dd0fb88'
  monitoringMetricsPublisher: '3913510d-42f4-4e42-8a64-420c390055eb'
}

resource vaultRole 'Microsoft.Authorization/roleAssignments@2022-04-01' = {
  name: guid(vault.id, functions.id, roles.keyVaultSecretsOfficer)
  scope: vault
  properties: { principalId: functions.identity.principalId, principalType: 'ServicePrincipal', roleDefinitionId: subscriptionResourceId('Microsoft.Authorization/roleDefinitions', roles.keyVaultSecretsOfficer) }
}

resource hubRole 'Microsoft.Authorization/roleAssignments@2022-04-01' = {
  name: guid(hub.id, functions.id, roles.iotHubDataContributor)
  scope: hub
  properties: { principalId: functions.identity.principalId, principalType: 'ServicePrincipal', roleDefinitionId: subscriptionResourceId('Microsoft.Authorization/roleDefinitions', roles.iotHubDataContributor) }
}

resource hubEventsRole 'Microsoft.Authorization/roleAssignments@2022-04-01' = {
  name: guid(hub.id, functions.id, roles.azureEventHubsDataReceiver)
  scope: hub
  properties: { principalId: functions.identity.principalId, principalType: 'ServicePrincipal', roleDefinitionId: subscriptionResourceId('Microsoft.Authorization/roleDefinitions', roles.azureEventHubsDataReceiver) }
}

resource storageRoles 'Microsoft.Authorization/roleAssignments@2022-04-01' = [for role in [roles.storageBlobDataOwner, roles.storageTableDataContributor, roles.storageQueueDataContributor]: {
  name: guid(storage.id, functions.id, role)
  scope: storage
  properties: { principalId: functions.identity.principalId, principalType: 'ServicePrincipal', roleDefinitionId: subscriptionResourceId('Microsoft.Authorization/roleDefinitions', role) }
}]

resource insightsRole 'Microsoft.Authorization/roleAssignments@2022-04-01' = {
  name: guid(insights.id, functions.id, roles.monitoringMetricsPublisher)
  scope: insights
  properties: { principalId: functions.identity.principalId, principalType: 'ServicePrincipal', roleDefinitionId: subscriptionResourceId('Microsoft.Authorization/roleDefinitions', roles.monitoringMetricsPublisher) }
}

// ---- outputs ----------------------------------------------------------------------------------

output cloudCode string = toLower(cloudCode)
output functionsName string = functions.name
output functionsHostName string = functions.properties.defaultHostName
output iotHubHostName string = hub.properties.hostName
output dpsIdScope string = dps.properties.idScope
output keyVaultName string = vault.name
output storageName string = storage.name
