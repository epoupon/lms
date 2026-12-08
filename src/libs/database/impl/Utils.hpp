/*
 * Copyright (C) 2021 Emeric Poupon
 *
 * This file is part of LMS.
 *
 * LMS is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LMS is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with LMS.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <cassert>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Wt/Dbo/Call.h>
#include <Wt/Dbo/Exception.h>
#include <Wt/Dbo/Query.h>
#include <Wt/Dbo/Session.h>
#include <Wt/Dbo/collection.h>
#include <Wt/WDateTime.h>

#include "core/ILogger.hpp"
#include "core/ITraceLogger.hpp"
#include "database/Types.hpp"

#include "DboAccess.hpp"
#include "Session.hpp"
#include "profiling/ScopedQueryProfiler.hpp"

namespace lms::db::utils
{
#define ESCAPE_CHAR_STR "\\"
    static inline constexpr char escapeChar{ '\\' };
    std::string escapeForLikeKeyword(std::string_view keywords);
    // LIKE pattern to match a folded_* column containing the keyword
    std::string createFoldedContainsPattern(std::string_view keyword);
    // LIKE pattern to match a folded_* column starting with the keyword
    std::string createFoldedStartsWithPattern(std::string_view keyword);

    Wt::WDateTime normalizeDateTime(const Wt::WDateTime& dateTime);

    template<typename Query>
    void applyRange(Query& query, std::optional<Range> range)
    {
        if (range)
        {
            query.limit(static_cast<int>(range->size));
            if (range->offset != 0)
                query.offset(static_cast<int>(range->offset));
        }
    }

    template<typename T>
    auto fetchFirstResult(const Wt::Dbo::collection<T>& collection)
    {
        LMS_SCOPED_TRACE_DETAILED("Database", "FetchFirstResult");
        return collection.begin();
    }

    template<typename T>
    void fetchNextResult(typename Wt::Dbo::collection<T>::const_iterator& it)
    {
        LMS_SCOPED_TRACE_DETAILED("Database", "FetchNextResult");
        it++;
    }

    template<typename T, typename Func>
    void forEachResult(const Wt::Dbo::collection<T>& collection, Func&& func)
    {
        typename Wt::Dbo::collection<T>::const_iterator it{ fetchFirstResult(collection) };
        while (it != collection.end())
        {
            func(*it);
            fetchNextResult<T>(it);
        }
    }

    template<typename T>
    struct QueryResultType;

    template<class ResultType, typename BindStrategy>
    struct QueryResultType<Wt::Dbo::Query<ResultType, BindStrategy>>
    {
        using type = ResultType;
    };

    // Entities must be fetched using the *Object variants, so that callers get values
    template<typename T>
    inline constexpr bool isObjectResult{ false };

    template<MappedEntity DboType>
    inline constexpr bool isObjectResult<Wt::Dbo::ptr<DboType>>{ true };

    namespace detail
    {
        template<typename Query, typename UnaryFunc>
        void forEachQueryResult(const Query& query, UnaryFunc&& func)
        {
            LMS_SCOPED_TRACE_DETAILED_WITH_ARG("Database", "ForEachQueryResult", "Query", query.asString());

            ScopedQueryProfiler queryProfiler{ query };
            forEachResult(query.resultList(), [&](const auto& result) {
                queryProfiler.suspend();
                func(result);
                queryProfiler.resume();
            });
        }

        // Wt's exception does not tell which query returned several rows
        template<typename Query>
        auto fetchQueryUniqueResult(const Query& query)
        {
            LMS_SCOPED_TRACE_DETAILED_WITH_ARG("Database", "FetchQuerySingleResult", "Query", query.asString());

            ScopedQueryProfiler queryProfiler{ query };
            try
            {
                return query.resultValue();
            }
            catch (const Wt::Dbo::NoUniqueResultException&)
            {
                LMS_LOG(DB, ERROR, "Query returned more than one result: " << query.asString());
                throw;
            }
        }
    } // namespace detail

    template<typename Query, typename UnaryFunc>
    void forEachQueryResult(const Query& query, UnaryFunc&& func)
    {
        static_assert(!isObjectResult<typename QueryResultType<Query>::type>, "Use forEachQueryObject");
        detail::forEachQueryResult(query, std::forward<UnaryFunc>(func));
    }

    template<typename Query, typename UnaryFunc>
    void forEachQueryObject(const Query& query, UnaryFunc&& func)
    {
        detail::forEachQueryResult(query, [&](const auto& result) {
            func(toEntity(result));
        });
    }

    template<typename T, typename Query>
    std::vector<T> fetchQueryResults(const Query& query)
    {
        static_assert(!isObjectResult<typename QueryResultType<Query>::type>, "Use fetchQueryObjects");
        LMS_SCOPED_TRACE_DETAILED_WITH_ARG("Database", "FetchQueryResults", "Query", query.asString());

        ScopedQueryProfiler queryProfiler{ query };
        auto collection{ query.resultList() };
        return std::vector<T>(collection.begin(), collection.end());
    }

    template<typename Query>
    std::vector<typename QueryResultType<Query>::type> fetchQueryResults(const Query& query)
    {
        return fetchQueryResults<typename QueryResultType<Query>::type>(query);
    }

    template<typename Query>
    auto fetchQueryObjects(const Query& query)
    {
        LMS_SCOPED_TRACE_DETAILED_WITH_ARG("Database", "FetchQueryResults", "Query", query.asString());

        ScopedQueryProfiler queryProfiler{ query };
        using ResultType = typename QueryResultType<Query>::type;
        std::vector<EntityOf<typename ResultType::pointed>> results;
        for (const auto& result : query.resultList())
            results.push_back(toEntity(result));

        return results;
    }

    template<typename Query>
    auto fetchQuerySingleResult(const Query& query)
    {
        static_assert(!isObjectResult<typename QueryResultType<Query>::type>, "Use fetchQuerySingleObject");
        return detail::fetchQueryUniqueResult(query);
    }

    template<typename Query>
    auto fetchQuerySingleObject(const Query& query)
    {
        using ResultType = typename QueryResultType<Query>::type;
        std::optional<EntityOf<typename ResultType::pointed>> res;
        if (const ResultType result{ detail::fetchQueryUniqueResult(query) })
            res = toEntity(result);

        return res;
    }

    template<typename ResultType, typename Query>
    std::vector<ResultType> execRangeQuery(Query& query, const std::optional<Range> range)
    {
        applyRange(query, range);
        return utils::fetchQueryResults<ResultType>(query);
    }

    template<typename Query>
    auto execRangeObjectQuery(Query& query, const std::optional<Range> range)
    {
        applyRange(query, range);
        return utils::fetchQueryObjects(query);
    }

    template<typename Query, typename UnaryFunc>
    void forEachQueryRangeResult(Query& query, std::optional<Range> range, UnaryFunc&& func)
    {
        if (range)
            applyRange(query, range);

        forEachQueryResult(query, std::forward<UnaryFunc>(func));
    }

    template<typename Query, typename UnaryFunc>
    void forEachQueryRangeObject(Query& query, std::optional<Range> range, UnaryFunc&& func)
    {
        if (range)
            applyRange(query, range);

        forEachQueryObject(query, std::forward<UnaryFunc>(func));
    }

    template<typename... Args>
    void executeCommand(Wt::Dbo::Session& session, std::string_view command, const Args&... args)
    {
        Wt::Dbo::Call call{ session.execute(std::string{ command }) };
        (call.bind(args), ...);

        {
            LMS_SCOPED_TRACE_DETAILED_WITH_ARG("Database", "ExecuteCommand", "Command", command);
            call.run();
        }
    }

    template<MappedEntity Object>
    EntityOf<Object> addObject(ISession& session, std::unique_ptr<Object> object)
    {
        checkWriteTransaction(session);

        if constexpr (requires { object->updateFoldedNames(); })
            object->updateFoldedNames();

        Wt::Dbo::Session& dboSession{ *getDboSession(session) };
        const Wt::Dbo::ptr<Object> ptr{ dboSession.add(std::move(object)) };
        dboSession.flush();

        return EntityOf<Object>{ toEntity(ptr) };
    }

    // Marked as modified, the object is kept by the session until the end of the transaction
    template<MappedEntity Object>
    Object& modifyObject(ISession& session, typename Object::IdType id)
    {
        checkWriteTransaction(session);
        assert(id.isValid());

        Object& dbo{ *getDboSession(session)->load<Object>(id.getValue()).modify() };
        dbo.syncIds();
        return dbo;
    }

    // Entities whose foreign keys can be set apply their ids to the relations in applyIds()
    // Entities with search/sort columns derive them from their names in updateFoldedNames(): names must only be written through addObject/updateObject
    template<MappedEntity Object>
    void updateObject(ISession& session, const EntityOf<Object>& entity)
    {
        Object& dbo{ modifyObject<Object>(session, entity.getId()) };
        static_cast<EntityOf<Object>&>(dbo) = entity;
        if constexpr (requires { dbo.applyIds(); })
            dbo.applyIds();
        if constexpr (requires { dbo.updateFoldedNames(); })
            dbo.updateFoldedNames();
    }

    template<typename Object>
    void destroyObjects(ISession& session, std::span<const typename Object::IdType> ids)
    {
        checkWriteTransaction(session);

        Wt::Dbo::Session& dboSession{ *getDboSession(session) };
        // Like Wt before its own queries: otherwise a pending update of a deleted row would be flushed later and fail
        dboSession.flush();

        const std::string query{ std::string{ "DELETE FROM " } + dboSession.tableName<Object>() + " WHERE id = ?" };
        for (typename Object::IdType id : ids)
            executeCommand(dboSession, query, id.getValue());
    }
} // namespace lms::db::utils