/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2025-2026 SEN Labs e.U.
 */

#include "UrlQuery.h"
#include "BaseEnricher.h"
#include "SocketHttp.h"
#include "SharedHttpSession.h"

#include <DataIO.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <String.h>

#include <time.h>
#include <SupportKit.h>
#include <TranslationUtils.h>
#include <Url.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fs_attr.h>
#include <vector>

#include <sen/SenList.h>
#include <stdexcept>
#include <string.h>

#include <private/netservices2/ExclusiveBorrow.h>
#include <private/netservices2/HttpFields.h>
#include <private/netservices2/HttpRequest.h>
#include <private/netservices2/HttpResult.h>
#include <private/netservices2/NetServicesDefs.h>
#include <private/shared/Json.h>

using namespace BPrivate::Network;
using namespace std::literals;

// a search with all fields of many results is not small, and the connection of a VM is not fast
static const bigtime_t kRequestTimeout = 10000;	// ms

BaseEnricher::BaseEnricher(const entry_ref* srcRef, MappingUtil* mapper)
    :
    fMapper(mapper),
    fHttpSession(sen::SharedHttpSession()),
    fLastHttpStatus(0),
    fSourceRef(*srcRef),
    fAttrInfoRead(false)
{
}

sen::ListConfig BaseEnricher::ListConfigOf(const char* attribute)
{
    if (!fAttrInfoRead) {
        fAttrInfoRead = true;
        fMapper->GetMimeTypeAttrInfo(&fSourceRef, &fAttrInfo);
    }
    return sen::ListConfigOf(fAttrInfo, attribute);
}

BaseEnricher::~BaseEnricher()
{
    // (the session of the process is not ours to delete, see SharedHttpSession.h)
}

/**
* high-level mapping from well known entity attributes to (external) service parameters.
*/
status_t BaseEnricher::MapAttrsToServiceParams(const BMessage *attrMsg, BMessage *serviceParamMsg)
{
    // map all message data using mapping table for names and source types for values
    char *key;
    uint32 type;
    const void* data;
    status_t result;
    ssize_t dataSize;

    for (int32 i = 0; i < attrMsg->CountNames(B_ANY_TYPE); i++) {
        result = attrMsg->GetInfo(B_ANY_TYPE, i, &key, &type);

        if (result != B_OK) {
            printf("could not read attribute info #%d from message, skipping: %s\n", i, strerror(result));
            continue;
        }

        result = attrMsg->FindData(key, type, 0, &data, &dataSize);
        if (result != B_OK) {
            printf("could not read attribute '%s' @%d from message, skipping: %s\n", key, i, strerror(result));
            return result;
        }

        // translate key from attribute name to service parameter name from mapping table
        const char* paramName = fMapper->ResolveAlias(key);
        if (paramName == NULL) {
            printf("could not find parameter mapping for attribute '%s', skipping.\n", key);
            continue;
        }

        // the values of an attribute that is a list (the attribute info of the type says so) are the values of the service parameter, one by one;
        // any other string is one value, whatever it contains (sento SenList.h: quotes, separator)
        if (type == B_STRING_TYPE) {
            BString valueStr(reinterpret_cast<const char*>(data), strnlen(reinterpret_cast<const char*>(data), dataSize));

            if (! valueStr.IsEmpty()) {
                const sen::ListConfig list = ListConfigOf(key);
                if (list.isList) {
                    for (const std::string& value : sen::list::Split(valueStr.String(), list.separator))
                        serviceParamMsg->AddString(paramName, value.c_str());
                } else {
                    serviceParamMsg->AddString(paramName, valueStr);
                }
            } else {
                printf("ignoring empty string value for attribute '%s' [%s]\n", paramName, key);
                continue;
            }
        } else {
            // add typed data, only convert on demand later
            serviceParamMsg->AddData(paramName, type, data, dataSize, false);
        }
    }
    return B_OK;
}

/**
* map all service data from input message to attributes using mapping table for names and source types for values.
* @serviceParamMsg  the data result from a service call using service parameters as keys.
* @attrMsg          target arributes message with optionally prefilled attributes.
*/
status_t BaseEnricher::MapServiceParamsToAttrs(const BMessage *serviceParamMsg, BMessage *attrMsg)
{
    // get attribute definitions from MIME type
    BMessage mimeAttrs;

    status_t result = fMapper->GetMimeTypeAttrs(&fSourceRef, &mimeAttrs);
    if (result != B_OK) {
        printf("failed to get MIME attribute definitions: %s\n", strerror(result));
        return result;
    }

    char*       paramName;
    type_code   type, attrType;
    int32       count;
    const void* data;
    ssize_t     dataSize;

    for (int32 i = 0; i < serviceParamMsg->CountNames(B_ANY_TYPE); i++) {

        result = serviceParamMsg->GetInfo(B_ANY_TYPE, i, &paramName, &type, &count);
        if (result != B_OK) {
            printf("could not read attribute info #%d from message, skipping: %s\n", i, strerror(result));
            continue;
        }

        // translate key from service parameter name back to attribute name using the mapping table
        const char* key = fMapper->ResolveAlias(paramName);
        if (key == NULL) {
            printf("no attribute mapping defined for parameter '%s', skipping.\n", paramName);
            continue;
        }

        // get service result value
        result = serviceParamMsg->FindData(paramName, type, &data, &dataSize);
        if (result != B_OK) {
            printf("could not read attribute '%s' @%d from message, skipping: %s\n", key, i, strerror(result));
            continue;
        }

        // finish mapping and write to result message
        switch(type) {
            case B_MESSAGE_TYPE: {
                printf("message mapping not supported here, try with ConvertMessageToArray().\n");
                break;
            }
            // handle collection values for Strings (stored as list in the service message): an attribute that is a list (the attribute info of
            // the type says so) gets them in one string, written as sento SenList.h has it (quotes for a value that has the separator);
            // any other attribute has one value, the first
            case B_STRING_TYPE: {
                std::vector<std::string> values;
                BString val;

                for (int32 v = 0; v < count; v++) {
                	val = serviceParamMsg->GetString(paramName, v, "");
                	if (! val.Trim().IsEmpty()) {
	                    values.push_back(val.String());
                	}
                }
                const sen::ListConfig list = ListConfigOf(key);
                BString value;
                if (list.isList)
                    value = sen::list::Join(values, list.separator).c_str();
                else if (! values.empty())
                    value = values.front().c_str();
                attrMsg->AddString(key, value);

                break;
            }
            default: {
                // get attribute type for mapped key
                attrType = mimeAttrs.GetInt32(key, B_STRING_TYPE);

                if (type == attrType) {
                    // the service gives what the attribute is: nothing to convert (these values were dropped before)
                    attrMsg->AddData(key, type, data, dataSize, false);
                    break;
                }

                // convert values if necessary
                printf("conflicting types for key %s: %d (service) vs %d (attr)...\n", key, (int) type, (int) attrType);

                // todo: naive quick solution for current pain points, see also https://dev.haiku-os.org/ticket/19444
                switch(type) {
                    case B_DOUBLE_TYPE: {
                        double val = std::floor(*(reinterpret_cast<const double*>(data)));
                        int32 intVal = static_cast<int32>(val);

                        switch(attrType) {
                            case B_INT32_TYPE:
                                attrMsg->AddInt32(key, intVal);
                                printf("  successfully converted Double to Int32: %d\n", (int) intVal);
                                break;
                            case B_TIME_TYPE: {
                                // a year (e.g. the year of publication) becomes the first moment of that year (UTC)
                                struct tm firstOfYear = {};
                                firstOfYear.tm_year = intVal - 1900;
                                firstOfYear.tm_mon  = 0;
                                firstOfYear.tm_mday = 1;
                                time_t time = timegm(&firstOfYear);
                                attrMsg->AddData(key, B_TIME_TYPE, &time, sizeof(time_t), true);
                                printf("  successfully converted year %d to Time\n", (int) intVal);
                                break;
                            }
                            case B_STRING_TYPE: {
                                std::string strVal = std::to_string(intVal);
                                attrMsg->AddString(key, strVal.c_str());
                                printf("  successfully converted Double to String: %s\n", strVal.c_str());
                                break;
                            }
                            default:
                                printf("  unsupported conversion, skipping.\n");
                        }
                        break;
                    }
                    default:
                        // (it was added with the type of the attribute but the bytes of another: a wrong value that looks right)
                        printf("  no conversion from type %d to %d, skipping.\n", (int) type, (int) attrType);
                }
            }
        }
    }
    return B_OK;
}

status_t BaseEnricher::ConvertMessageMapsToArray(const BMessage* srcMessage, BMessage* resultMsg, BStringList* keys)
{
    status_t    result;

    char*       key;
    uint32      type;
    int32       count;
    const void* data;
    ssize_t     dataSize;

    for (int i = 0; i < srcMessage->CountNames(B_ANY_TYPE); i++) {
        result = srcMessage->GetInfo(B_ANY_TYPE, i, &key, &type, &count);
        if (result != B_OK) {
            printf("could not read src message at index %d, aborting: %s\n", i, strerror(result));
            return result;
        }

        result = srcMessage->FindData(key, type, &data, &dataSize);
        if (result != B_OK) {
            printf("could not read src message value for key %s, aborting: %s\n", key, strerror(result));
            return result;
        }

        if ((type != B_MESSAGE_TYPE) || (keys != NULL && !(keys->HasString(key))) ) {
            printf("not converting non-message attribute %s, adding as is.\n", key);

            // still add to result as is
            resultMsg->AddData(key, type, data, dataSize, false);
            continue;
        }

        BMessage valueMapMsg;
        result = valueMapMsg.Unflatten(reinterpret_cast<const char*>(data));
        if (result != B_OK) {
            printf("could not read the value map of key %s, skipping: %s\n", key, strerror(result));
            continue;
        }

        result = ConvertSingleMessageMapToArray(&valueMapMsg, key, resultMsg);
        if (result != B_OK) {
            return result;
        }
    }

    printf("successfully converted value map msg to array values:\n");
    resultMsg->PrintToStream();

    return B_OK;
}

status_t BaseEnricher::ConvertSingleMessageMapToArray(const BMessage* msg, const char* originalKey, BMessage* resultMsg)
{
    if (msg == NULL) {
        printf("no message given!\n");
        return B_NOT_INITIALIZED;
    }

    char*       mapKey;
    uint32      type;
    const void* data;
    ssize_t     dataSize;
    int32       count;
    status_t    result;

    for (int i = 0; i < msg->CountNames(B_ANY_TYPE); i++) {
        result = msg->GetInfo(B_ANY_TYPE, i, &mapKey, &type, &count);
        if (result != B_OK) {
            printf("could not read msg info for map key at index %d, aborting: %s\n", i, strerror(result));
            return result;
        }
        // check if we can/should map the entry, i.e. key is a number
        try {
            (void) std::stoi(mapKey);
        }
        catch (std::invalid_argument const& ex)
        {
            printf("could not convert map key %s, skipping: %s\n", mapKey, ex.what());
            continue;
        }
        catch (std::out_of_range const& ex)
        {
            printf("could not convert map key %s, skipping: %s\n", mapKey, ex.what());
            continue;
        }

        result = msg->FindData(mapKey, type, &data, &dataSize);
        if (result != B_OK) {
            printf("could not read msg map data for key %s, aborting: %s\n", mapKey, strerror(result));
            return result;
        }

        result = resultMsg->AddData(originalKey, type, data, dataSize, false);
        if (result != B_OK) {
            printf("could not add data for key %s to result msg, aborting: %s\n", originalKey, strerror(result));
            return result;
        }
    }
    // all done successfully!
    return B_OK;
}

// HTTP query support

status_t BaseEnricher::CreateHttpApiUrl(const char* apiUrlPattern, const BMessage* apiParamMapping, BUrl* resultUrl)
{
    BString resultStr(apiUrlPattern);

    // replace placeholders using translation table provided
    char        *variable;
    const char  *value;
    type_code   type;
    status_t    result;

    for (int32 i = 0; i < apiParamMapping->CountNames(B_STRING_TYPE); i++) {
        result = apiParamMapping->GetInfo(B_STRING_TYPE, i, &variable, &type);
        if (result != B_OK) {
            printf("cannot process argument mapping: %s\n", strerror(result));
            return result;
        }
        // replace variable with provided value
        value = apiParamMapping->GetString(variable);
        if (value == NULL) {
            printf("argument mapping is missing parameter '%s'.\n", variable);
            return B_BAD_DATA;
        }
        BString placeholder(variable);
        placeholder.Prepend("$");       // replace entire placeholder, not just variable name
        resultStr.ReplaceAll(placeholder.String(), value);
    }

    *resultUrl = resultStr;

    return B_OK;
}

status_t BaseEnricher::FetchByHttpQuery(const BUrl& apiBaseUrl, BMessage *msgQuery, BMessage *msgResult)
{
    BString request;
    status_t result;
    BUrl queryUrl(apiBaseUrl);

    // add all message data to Url as request params
    for (int32 i = 0; i < msgQuery->CountNames(B_ANY_TYPE); i++) {
        char *key;
        uint32 type;
        int32  count;
        result = msgQuery->GetInfo(B_ANY_TYPE, i, &key, &type, &count);

        if (result == B_OK) {
            // take first non-empty valid value (supports fallback mappings)
            const void* data;
            ssize_t dataSize;
            int32 valIndex = 0;

            if (count > 1) {
                printf("got %d values for key %s, taking first non-empty valid value...\n", count, key);
            }
            bool valFound = false;
            while (!valFound && valIndex < count) {
                result = msgQuery->FindData(key, type, valIndex, &data, &dataSize);
                if (result != B_OK || dataSize == 0) {
                    valIndex++;
                } else {
                    valFound = true;
                }
            }

            if (result == B_OK) {
                if (count > 1) {
                    printf("got value %s at index %d\n", (const char*)data, valIndex);
                }
                BString value;
                switch(type){
                    case B_STRING_TYPE: {
                        value << (const char*) data;
                        // omit empty values
                        if (value.Trim().IsEmpty())
                        	continue;
                        // (a list was split into values by MapAttrsToServiceParams: the first of them is taken above, a value is a value)
                        break;
                    }
                    case B_INT32_TYPE:
                        value << (*(const int32*) data);
                        break;
                    case B_DOUBLE_TYPE:
                        value << (*(const double*) data);
                        break;
                    case B_FLOAT_TYPE:
                        value << (*(const float*) data);
                        break;
                    case B_BOOL_TYPE:
                        value << (int) *((const bool*) data);
                        break;
                    // TODO: cover remaining types!
                    default:
                        printf("unsupported type %u, skipping.\n", (unsigned) type);
                        continue;
                }
                if (! request.IsEmpty()) {
                    request << "&";
                }
                request << key << "=" << sensei::EncodeQueryValue(value.String()).c_str();
            } else {
                printf("failed to fetch message data for key '%s': %s\n", key, strerror(result));
            }
        }
    }

    queryUrl.SetRequest(request);

    return FetchRemoteJson(queryUrl, *msgResult);
}

status_t BaseEnricher::FetchRemoteJson(const BUrl& httpUrl, BMessage& jsonMsgResult)
{
    std::string resultBody;
    status_t result = FetchRemoteContent(httpUrl, &resultBody);

    if (result != B_OK) {
        printf("error accessing remote API: %s\n", strerror(result));
        return result;
    }

    return BJson::Parse(resultBody.c_str(), jsonMsgResult);
}

// the address for the log: the key of a service and the e-mail address of the user (`api_key=...`, `mailto=...`, in the address as some services have them) are not printed
static BString
LoggedUrl(const BUrl& url)
{
    BString text(url.UrlString());
    for (const char* secret : {"api_key=", "mailto=", "email="}) {
        const int32 at = text.FindFirst(secret);
        if (at < 0)
            continue;
        const int32 start = at + strlen(secret);
        int32 end = text.FindFirst("&", start);
        if (end < 0)
            end = text.Length();
        text.Remove(start, end - start);
        text.Insert("***", start);
    }
    return text;
}

const char* BaseEnricher::_UserAgent() const
{
    return fUserAgent.empty() ? "Haiku/SEN (Senity Book Enricher)" : fUserAgent.c_str();
}

status_t BaseEnricher::_FetchOverSocket(const BUrl& httpUrl, std::string* resultBody)
{
    printf("sending HTTP request %s over a socket...\n", LoggedUrl(httpUrl).String());
    int httpStatus = 0;
    status_t result = sensei::SocketGet(httpUrl.UrlString().String(), _UserAgent(), "*/*", resultBody, &httpStatus);
    fLastHttpStatus = httpStatus;
    if (result == B_OK)
        printf("got HTTP result with BODY length %zu\n", resultBody->size());
    return result == B_OK ? B_OK : (result == B_ENTRY_NOT_FOUND || result == B_NOT_ALLOWED || result == B_BUSY ? B_ERROR : result);
}

status_t BaseEnricher::FetchRemoteContent(const BUrl& httpUrl, std::string* resultBody)
{
    fLastHttpStatus = 0;
    // Wikimedia sends a header with an empty value (valid, RFC 9110); Haiku's client throws an exception for it that ends the program (a bug of Haiku): those hosts are asked over a socket
    if (httpUrl.HasHost() && sensei::NeedsSocketClient(httpUrl.Host().String()))
        return _FetchOverSocket(httpUrl, resultBody);

    auto request = BHttpRequest(httpUrl);
    request.SetTimeout(kRequestTimeout);

    auto fields = request.Fields();
    fields.AddField("User-Agent"sv, std::string_view(_UserAgent()));
    fields.AddField("Accept"sv, "*/*"sv);
    if (!fBearerToken.empty()) {
        const std::string authorization = "Bearer " + fBearerToken;
        fields.AddField("Authorization"sv, std::string_view(authorization));
    }
    // (Fields() is a const reference and `fields` a copy: the headers are in the request only after this. Until it was here none of them was sent: no User-Agent, no Accept, no token.)
    request.SetFields(fields);

	auto body = make_exclusive_borrow<BMallocIO>();
    BHttpStatus status;

    printf("sending HTTP request %s...\n", LoggedUrl(httpUrl).String());

    try {
        auto result = fHttpSession->Execute(std::move(request), BBorrow<BDataIO>(body));
        // the Status() call will block until full response has been received
        status = result.Status();
        fLastHttpStatus = status.code;
        result.Body();  // synchronize with BBorrow buffer (see HttpSession::Execute docs)
    } catch (const BPrivate::Network::BNetworkRequestError& err) {
        return err.ErrorCode();
    } catch (const BPrivate::Network::BError& err) {
        // (the answer could not be read by Haiku's client, e.g. a header with an empty value that it wrongly refuses; the same request over a socket reads it)
        printf("Haiku's HTTP client could not read the answer (%s), trying a socket\n", err.Message());
        return _FetchOverSocket(httpUrl, resultBody);
    }
    if (status.code >= 200 && status.code < 400) {
        try {
            std::string bodyContent = std::string(reinterpret_cast<const char*>(body->Buffer()), body->BufferLength());
            *resultBody = bodyContent;
            printf("got HTTP result with BODY length %zu\n", (size_t) body->BufferLength());
         } catch (const BPrivate::Network::BBorrowError& err) {
            return B_ERROR;
         }
    } else {
        printf("HTTP error %d reading from URL %s: %s\n",
            status.code, LoggedUrl(httpUrl).String(), status.text.String());
        return B_ERROR;
    }
    return B_OK;
}
