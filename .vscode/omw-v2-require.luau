-- Resolve OpenMW's VFS module names in the editor. The engine reads the original source.
return {
    transformSource = function(source, context)
        local path = context.filePath:gsub("\\", "/")
        if not path:find("/files/data/scripts/omw-v2/", 1, true) then
            return nil
        end

        local edits = {}
        local lineNumber = 0
        for line in (source .. "\n"):gmatch("([^\n]*)\n") do
            lineNumber += 1
            local name = line:match([=[^%s*[%w_.,%s]+=%s*require%s*%(%s*['"](scripts%.omw%-v2%.[%w_.]+)['"]]=])
                or line:match([=[^%s*return%s+require%s*%(%s*['"](scripts%.omw%-v2%.[%w_.]+)['"]]=])
            if name then
                local column = assert(line:find(name, 1, true))
                table.insert(edits, {
                    startLine = lineNumber,
                    startColumn = column,
                    endLine = lineNumber,
                    endColumn = column + #name,
                    newText = "@omw-v2/" .. name:sub(#"scripts.omw-v2." + 1):gsub("%.", "/"),
                })
            end
        end
        return edits
    end,
} :: PluginApi
