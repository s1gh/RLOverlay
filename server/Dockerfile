FROM mcr.microsoft.com/dotnet/sdk:10.0 AS build
WORKDIR /src
COPY Server.csproj ./
RUN dotnet restore Server.csproj
COPY *.cs ./
COPY config/tiles.json ./config/tiles.json
RUN dotnet publish Server.csproj -c Release --no-restore -o /out

FROM mcr.microsoft.com/dotnet/aspnet:10.0
WORKDIR /app
COPY --from=build /out/ ./
RUN mkdir /data && chown app:app /data
ENV DATA_DIR=/data ASPNETCORE_HTTP_PORTS=3000
USER app
EXPOSE 3000
ENTRYPOINT ["dotnet", "Server.dll"]
